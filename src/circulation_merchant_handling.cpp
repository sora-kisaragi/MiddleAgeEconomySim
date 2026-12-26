#include "circulation/merchant_handling.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"
#include "market/market.h"

namespace economy::circulation {

std::map<ActorId, Quantity> merchantHandlingRules(const ValidatedSettings& settings) {
    std::map<ActorId, Quantity> rules;
    for (const auto& [merchant, profile] : settings.values().merchants) {
        rules.emplace(merchant, Quantity(profile.units_per_labor));
    }
    return rules;
}

} // namespace economy::circulation

using namespace economy;
using namespace economy::circulation;

void RuntimeGoods::validateMerchantCycle(const MerchantRestockCycle& cycle, std::uint64_t day,
    const std::set<ActorId>& businesses) const {
    if (cycle.day != day || !cycle.maximum_orders_per_business || !cycle.results.empty() ||
        !validDecisionId(cycle.run_id) || !validHash(cycle.config_hash)) {
        throw std::invalid_argument("invalid merchant restock cycle");
    }
    validateMerchantPreferenceRanges(cycle.preferences);
    for (auto business : businesses) {
        if (isRetailer(business) && !service_.merchantHandling(business, day)) {
            throw std::invalid_argument("configured retail fleet has a store without a handling rule");
        }
    }
    std::set<std::pair<ActorId, ProductId>> wholesale;
    for (const auto& quote : cycle.wholesale) {
        if (!businesses.count(quote.seller) || isRetailer(quote.seller) || !quote.price.value() ||
            !validPlanCounter(quote.version) || !service_.productCatalog().count(quote.product) ||
            !wholesale.emplace(quote.seller, quote.product).second) {
            throw std::invalid_argument("invalid or duplicate wholesale quote");
        }
    }
    for (const auto& [merchant, plan] : cycle.merchants) {
        if (!businesses.count(merchant) || !service_.merchantHandling(merchant, day).has_value()) {
            throw std::invalid_argument("merchant plan needs an active handling rule");
        }
        std::set<ProductId> listed;
        for (const auto& item : plan.products) {
            if (!service_.productCatalog().count(item.product) || !listed.insert(item.product).second ||
                !item.price.today.value()) throw std::invalid_argument("invalid merchant restock product");
        }
        const auto& business = registry_.actor(merchant);
        const auto& owner = registry_.actor(*business.owner_person_id);
        if (!owner.active || !owner.personality) throw std::invalid_argument("merchant has no active controller");
        (void)planMerchantRestocking(merchant, day, plan.products, {}, Money(0), plan.tomorrow_reserve,
                                     plan.repayment_reserve, cycle.preferences, *owner.personality);
    }
}

void RuntimeGoods::openWholesaleQuotes(const MerchantRestockCycle& cycle) {
    if (cycle.day != day_) throw std::invalid_argument("wholesale quotes must belong to today's market");
    for (const auto& row : cycle.wholesale) {
        service_.publishQuote(row.seller, row.product, row.price, day_, row.version, TradeChannel::Wholesale);
    }
}

MerchantRestockResult RuntimeGoods::restockMerchant(const MerchantRestockCycle& cycle, ActorId merchant, const Market& market) {
    const auto& actor = registry_.actor(merchant);
    if (cycle.day != day_ || !actor.owner_person_id) throw std::invalid_argument("wrong merchant restock day or owner");
    const auto handling = service_.merchantHandling(merchant, day_);
    if (!handling) throw std::invalid_argument("merchant restock requires configured handling");
    const auto& input = cycle.merchants.at(merchant);
    const auto& person = registry_.actor(*actor.owner_person_id);
    auto products = input.products;
    std::map<ProductId, Quantity> holdings;
    for (auto& item : products) {
        item.stock = service_.saleableQuantity(merchant, item.product);
        item.inventory_book = service_.inventoryBookValue(merchant, item.product);
        holdings.emplace(item.product, item.stock);
        if (const auto price = service_.findQuote(merchant, item.product, day_, TradeChannel::Retail)) {
            item.price.today = price->unit_price;
        } else {
            const auto label = std::find_if(products_.begin(), products_.end(),
                [&](const auto& product) { return product.second == item.product; });
            if (label == products_.end()) throw std::logic_error("merchant product is absent from runtime catalog");
            const auto market_price = market.getPrice(label->first);
            if (market_price > 0) item.price.today = Money(market_price);
            service_.publishQuote(merchant, item.product, item.price.today, day_, 1, TradeChannel::Retail,
                                  registry_.storeFor(merchant));
        }
    }
    std::vector<ObservedQuote> offers;
    for (auto quote : service_.publicQuotes(day_)) {
        if (quote.channel == TradeChannel::Wholesale) {
            offers.push_back({quote, service_.saleableQuantity(quote.seller, quote.product)});
        }
    }
    // Reserve budget only for offers the default restock policy can select.
    const auto plans = planMerchantRestocking(merchant, day_, products, offers, Money(cash(merchant)),
        input.tomorrow_reserve, input.repayment_reserve, cycle.preferences, *person.personality,
        MerchantBudgetOffers::MeetsTargetMargin);
    MerchantRestockResult result;
    std::map<ProductId, Quantity> today_sales;
    for (const auto& plan : plans) {
        const auto forecast = foodQuantityCeiling(plan.demand.units, Quantity(plan.demand.days));
        today_sales.emplace(plan.product, Quantity(forecast));
        const auto existing_sale = std::min(forecast, holdings.at(plan.product).value());
        const auto spare = handling->remaining.subtract(result.capacity_reserved_for_sales);
        result.capacity_reserved_for_sales = result.capacity_reserved_for_sales.add(Quantity(std::min(spare.value(), existing_sale)));
    }

    for (auto plan : plans) {
        const auto capacity = service_.merchantHandling(merchant, day_)->remaining.value();
        const auto spare = std::max<std::int64_t>(0, capacity - result.capacity_reserved_for_sales.value());
        const auto stock = holdings.at(plan.product);
        if (const auto frozen = input.confirmed_target.find(plan.product); frozen != input.confirmed_target.end()) {
            plan.target = frozen->second;
            plan.shortage = Quantity(std::max<std::int64_t>(0, plan.target.value() - stock.value()));
        }
        if (input.confirmed_stock_budget) {
            const auto left = std::max<std::int64_t>(0, input.confirmed_stock_budget->value() - result.spending.value());
            plan.restock_budget = Money(std::min(left, plan.restock_budget.value()));
        }
        const auto wanted_for_today = std::max<std::int64_t>(0, today_sales.at(plan.product).value() - stock.value());
        const auto today = std::min({spare / 2, wanted_for_today, plan.shortage.value()});
        const auto future = std::min(spare - today * 2,
            std::max<std::int64_t>(0, plan.shortage.value() - std::max(today, wanted_for_today)));
        const Quantity desired(today + future);
        const Money usable_budget(std::min(cash(merchant), plan.restock_budget.value()));
        if (cycle.observe_limits) {
            result.observed_limits.emplace(plan.product, MerchantRestockLimits{
                Quantity(capacity), plan.target, desired, usable_budget, plan.target_margin_bps});
        }
        if (!desired.value() || !plan.restock_budget.value() || result.orders >= cycle.maximum_orders_per_business) continue;
        plan.target = stock.add(desired);
        plan.shortage = desired;
        ObservationParameters params;
        params.purpose = "merchant-restock";
        params.target_product = plan.product;
        params.required = plan.target;
        params.budget = usable_budget;
        params.constraints.channels = {TradeChannel::Wholesale};
        params.constraints.max_quantity = desired;
        params.constraints.max_amount = params.budget;
        if (const auto existing = service_.productIntent(merchant, day_, plan.product)) params.existing_intent = existing->id;
        Quantity acquired(0);
        while (result.orders < cycle.maximum_orders_per_business && acquired.value() < desired.value()) {
            params.constraints.max_quantity = desired.subtract(acquired);
            const auto time = GameTime(day_, 7, ++sequence_);
            const auto observation = buildObservation(registry_, service_, merchant, time, params);
            const auto candidates = merchantPurchaseCandidates(plan, observation, 64);
            const auto request = makeDecisionRequest(registry_, service_,
                {cycle.run_id, "d" + std::to_string(day_) + ".p7.a" + std::to_string(merchant.value()) +
                    ".stock.s" + std::to_string(time.sequence_in_day), merchant, time, "restock",
                 {cycle.config_hash, "traits.v1", "merchant-orders.v1", "merchant.v1"}, params, candidates});
            const auto action = choose(request, MerchantRestockPolicy());
            if (action.receipt.status == ReceiptStatus::Passed) break;
            if (std::holds_alternative<SetPurchaseIntentAction>(action.selected.action)) {
                if (action.receipt.status != ReceiptStatus::Applied || !action.receipt.intent) {
                    throw std::logic_error("merchant product intent rejected");
                }
                params.existing_intent = action.receipt.intent;
                continue;
            }
            ++result.orders;
            if (action.receipt.status == ReceiptStatus::Rejected) break;
            if (!action.settlement || action.receipt.status != ReceiptStatus::Applied) {
                throw std::logic_error("merchant restock did not fully settle");
            }
            acquired = acquired.add(action.settlement->filled_quantity);
            result.spending = result.spending.add(action.settlement->amount);
        }
        result.secured.emplace(plan.product, acquired);
        result.capacity_reserved_for_sales = result.capacity_reserved_for_sales.add(
            Quantity(std::min(today, acquired.value())));
    }
    return result;
}
