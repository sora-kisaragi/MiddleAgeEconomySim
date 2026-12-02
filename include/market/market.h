#ifndef MARKET_H
#define MARKET_H

#include <string>
#include <map>
#include <set>
#include <cstdint>
#include <cmath>
#include <limits>
#include <algorithm>
#include <stdexcept>
#include "../agent/person.h"
#include "../market/business.h"

class Market {
private:
    std::map<std::string, int> price;
    std::map<std::string, int64_t> daily_demand;
    std::map<std::string, int64_t> daily_supply;
    std::map<std::string, int64_t> intent_demand;
    std::optional<std::uint64_t> intent_closed_day;
    std::map<std::string, int> opening_price;
    std::shared_ptr<RuntimeGoods> runtime_goods;
    std::map<std::string, std::set<economy::ActorId>> ownership_listings;
    float price_volatility;
    
    static constexpr float MAX_VOLATILITY = 2.0f;    // Cap volatility to prevent instability

public:
    Market() : price_volatility(0.1f) {}
    
    void bindGoods(std::shared_ptr<RuntimeGoods> goods) {
        if (!goods || (runtime_goods && runtime_goods != goods)) throw std::logic_error("goods ledger already bound");
        runtime_goods = std::move(goods);
    }
    bool usesGoods(const std::shared_ptr<RuntimeGoods>& goods) const { return goods && runtime_goods == goods; }
    void beginGoodsDay() {
        if (!runtime_goods) return;
        runtime_goods->beginDay();
    }
    // Driver calls this only after real production has committed to the ledger.
    void noteAdditionalSupply(const std::string& product, std::int64_t quantity) {
        if (!runtime_goods || quantity < 0) throw std::invalid_argument("invalid supply");
        auto& amount = daily_supply[product];
        if (quantity > std::numeric_limits<std::int64_t>::max() - amount) throw std::overflow_error("supply overflow");
        amount += quantity;
    }
    void captureGoodsSupply() {
        if (!runtime_goods) return;
        for (const auto& row : price) daily_supply[row.first] = getStock(row.first);
    }
    bool hasGoodsLedger() const { return bool(runtime_goods); }
    void listOwner(Business& business) {
        if (!runtime_goods || business.runtime_goods != runtime_goods) throw std::logic_error("wrong goods ledger");
        if (!business.id || !runtime_goods->isActiveBusiness(*business.id))
            throw std::invalid_argument("listing requires active registered business");
        runtime_goods->balance(*business.id, business.product);
        ownership_listings[business.product].insert(*business.id);
    }

    // Getter methods for encapsulated data
    float getPriceVolatility() const { return price_volatility; }
    void setPriceVolatility(float volatility) { 
        price_volatility = std::max(0.0f, std::min(volatility, MAX_VOLATILITY)); 
    }

    // Public interface methods
    int getPrice(const std::string& product) const {
        auto it = price.find(product);
        return it != price.end() ? it->second : 0;
    }

    int getStock(const std::string& product) const {
        if (runtime_goods) {
            std::int64_t total = 0;
            const auto owners = ownership_listings.find(product);
            if (owners != ownership_listings.end()) for (const auto owner : owners->second) {
                if (!runtime_goods->isActiveBusiness(owner)) continue;
                const auto amount = runtime_goods->balance(owner, product);
                if (amount > std::numeric_limits<int>::max() - total) throw std::overflow_error("listing total overflow");
                total += amount;
            }
            return static_cast<int>(total);
        }
        return 0;
    }

    // Explicit recalculation uses the day's opening price, so repeated calls are idempotent.
    void updatePrice(const std::string& product) {
        auto initial = opening_price.find(product);
        if (initial == opening_price.end()) return;
        if(runtime_goods) intent_demand.at(product)=intent_closed_day && *intent_closed_day==runtime_goods->currentDay()
            ?0:runtime_goods->intentProductDemand(product);
        const int64_t supply = daily_supply[product];
        const int64_t demand = economy::checkedAdd(daily_demand[product],intent_demand[product]);
        if (supply == 0 && demand == 0) { price[product]=initial->second; return; }

        const double change = static_cast<double>(price_volatility) *
            (static_cast<double>(demand) - supply) / std::max<int64_t>(1, supply);
        const double next_price = initial->second * (1.0 + change);
        price[product] = static_cast<int>(std::round(std::clamp(
            next_price, 1.0, static_cast<double>(std::numeric_limits<int>::max()))));
    }

    economy::Quote publishQuote(Business& seller, const std::string& product, std::int64_t unit_price,
                                economy::TradeChannel channel, std::uint64_t price_version) {
        if(!runtime_goods || seller.runtime_goods!=runtime_goods || !seller.id || seller.product!=product)
            throw std::invalid_argument("quote seller binding mismatch");
        listOwner(seller);
        return runtime_goods->publishOffer(*seller.id,product,unit_price,channel,price_version);
    }
    std::optional<economy::SettlementResult> transactOrder(Agent* buyer, Business* seller,
            const std::string& product, std::int64_t quantity,
            std::optional<std::int64_t> max_payment={}, bool allow_partial=false,
            unsigned int phase=6) {
        if(!buyer || !seller || !runtime_goods || product.empty() || seller->product!=product || quantity<=0 ||
            (max_payment && *max_payment<0) || buyer->runtime_goods!=runtime_goods || seller->runtime_goods!=runtime_goods ||
            !buyer->id || !seller->id) return {};
        try {
            runtime_goods->validateActor(*seller->id,economy::ActorKind::Business);
            // Registry kinds, rather than raw pointers, determine the channel.
            const auto owners=ownership_listings.find(product);
            if(owners==ownership_listings.end() || !owners->second.count(*seller->id)) return {};
            const auto quote=runtime_goods->ensureOffer(*buyer->id,*seller->id,product,getPrice(product));
            const auto budget=max_payment.value_or(std::numeric_limits<std::int64_t>::max());
            if(const auto intent=runtime_goods->purchaseIntent(*buyer->id,product)) {
                const auto result=runtime_goods->placeOrder(*buyer->id,intent->id,quote,quantity,budget,allow_partial,phase);
                syncIntentDemand();return result;
            }
            const auto desired=std::min(quantity,std::min(buyer->cash(),budget)/quote.unit_price.value());
            auto& demand=daily_demand[product];
            if(desired>std::numeric_limits<std::int64_t>::max()-demand) return {};
            const auto result=runtime_goods->trade(*buyer->id,quote,quantity,budget,allow_partial,phase);
            if(result.status!=economy::SettlementStatus::Rejected ||
                result.reason==economy::SettlementReason::InsufficientGoods || result.reason==economy::SettlementReason::UsedTool)
                demand+=desired;
            return result;
        } catch(const std::out_of_range&) { return {}; }
          catch(const std::invalid_argument&) { return {}; }
    }
    std::optional<economy::SettlementResult> placeOrder(Agent* buyer,Business* seller,
            economy::IntentId intent,const std::string& product,std::int64_t quantity,
            std::optional<std::int64_t> max_payment={},bool partial=false) {
        if(!buyer || !seller || !runtime_goods || !buyer->id || !seller->id || quantity<=0 ||
            buyer->runtime_goods!=runtime_goods || seller->runtime_goods!=runtime_goods || seller->product!=product ||
            (max_payment && *max_payment<0)) return {};
        const auto owners=ownership_listings.find(product);
        if(owners==ownership_listings.end() || !owners->second.count(*seller->id)) return {};
        const auto quote=runtime_goods->ensureOffer(*buyer->id,*seller->id,product,getPrice(product));
        const auto result=runtime_goods->placeOrder(*buyer->id,intent,quote,quantity,
            max_payment.value_or(std::numeric_limits<std::int64_t>::max()),partial);
        syncIntentDemand();return result;
    }
    economy::SettlementResult cancelOrder(Agent& buyer,economy::OrderId order) {
        if(!runtime_goods || buyer.runtime_goods!=runtime_goods || !buyer.id) throw std::invalid_argument("cancel binding mismatch");
        const auto result=runtime_goods->cancelOrder(*buyer.id,order);syncIntentDemand();return result;
    }
    bool transact(Person* buyer, Business* seller, const std::string& product, int quantity,
                  unsigned int phase=6) {
        if(!buyer || !buyer->id || !runtime_goods) return false;
        try { runtime_goods->validateActor(*buyer->id,economy::ActorKind::Person); }
        catch(const std::out_of_range&) { return false; }
        catch(const std::invalid_argument&) { return false; }
        const auto result=transactOrder(buyer,seller,product,quantity,{},false,phase);
        return result && result->status==economy::SettlementStatus::Succeeded;
    }

    void registerProduct(const std::string& product, int initial_price) {
        if (product.empty()) throw std::invalid_argument("Product name must not be empty");
        if (initial_price <= 0) throw std::invalid_argument("Price must be positive");
        addProduct(product, initial_price);
    }

    // Retained rejection-only signatures for callers migrating old APIs.
    // Listings must refer to a registered owner via listOwner().
    bool sell(const std::string&, int, int) { return false; }
    int buy(const std::string&, int) {
        throw std::logic_error("purchase requires registered buyer and seller");
    }

    // Close the day, then carry the remaining goods into the next day's supply.
    void clearDaily() {
        for (const auto& entry : price) {
            const auto& product = entry.first;
            updatePrice(product);
            opening_price[product] = price[product];
            daily_demand[product] = 0;
            intent_demand[product] = 0;
            daily_supply[product] = getStock(product);
        }
        if(runtime_goods) intent_closed_day=runtime_goods->currentDay();
        for(auto& row:intent_demand) row.second=0;
    }

private:
    void syncIntentDemand() {
        for(const auto& row:price) intent_demand.at(row.first)=intent_closed_day && *intent_closed_day==runtime_goods->currentDay()
            ?0:runtime_goods->intentProductDemand(row.first);
    }
    void addProduct(const std::string& product, int initial_price) {
        price[product] = initial_price;
        opening_price[product] = initial_price;
        daily_demand[product] = 0;
        intent_demand[product] = 0;
        daily_supply[product] = 0;
    }

    void addDemand(const std::string& product, int quantity) {
        if (daily_demand[product] > std::numeric_limits<int64_t>::max() - quantity) {
            throw std::overflow_error("Daily demand exceeds int64 range");
        }
        daily_demand[product] += quantity;
    }
};

#endif // MARKET_H
