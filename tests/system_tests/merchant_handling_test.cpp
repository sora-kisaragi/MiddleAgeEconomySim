#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/merchant_handling.h"
#include "core/settlement_service.h"
#include "system/simulation.h"

#include <gtest/gtest.h>

using namespace economy;

namespace {

struct Shops {
    ActorRegistry actors = ActorRegistry::fromSpecs({
        {"merchant", "商人", ActorKind::Person}, {"buyer", "買い手", ActorKind::Person},
        {"farmer", "農場主", ActorKind::Person}, {"farm", "農場", ActorKind::Business, "farmer"},
        {"shop", "商店", ActorKind::Business, "merchant", true}, {"other", "別店舗", ActorKind::Business, "merchant", true},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    ActorId owner = id("merchant"), buyer = id("buyer"), farm = id("farm"), shop = id("shop"), other = id("other");
    ActorId government = id("government");
    ProductId wheat{1}, bread{2};
    std::uint64_t number = 0;
    std::optional<SettlementStage> fail;
    SettlementService ledger{actors, openingCash(), [&](SettlementStage s) {
        if (fail == s) throw std::runtime_error("injected commercial settlement fault");
    }, openingGoods()};
    Quote wheat_in = ledger.publishQuote(farm, wheat, Money(5), 1, 1, TradeChannel::Wholesale);
    Quote wheat_out = ledger.publishQuote(shop, wheat, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(shop));
    Quote bread_out = ledger.publishQuote(shop, bread, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(shop));
    Quote other_out = ledger.publishQuote(other, bread, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(other));

    ActorId id(const std::string& key) const { return actors.actorByKey(key).id; }

    GoodsSetup openingGoods() const {
        GoodsSetup data;
        data.products = {wheat, bread};
        data.balances = {{{farm, wheat}, Quantity(8)}, {{shop, bread}, Quantity(5)}, {{other, bread}, Quantity(5)}};
        data.merchant_units_per_labor = {{shop, Quantity(4)}, {other, Quantity(4)}};
        return data;
    }

    std::map<AccountId, Money> openingCash() const {
        return {{actors.accountFor(shop).id, Money(100)}, {actors.accountFor(other).id, Money(20)},
                {actors.accountFor(buyer).id, Money(100)}};
    }

    std::string hash() const { return std::string(64, 'a'); }
    GameTime time(unsigned phase) const { return GameTime(1, phase, number); }

    void staff(Quantity capacity) {
        ++number;
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(number), hash(), ledger.stateVersion(), time(1),
            government, {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
        ++number;
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(number), hash(), ledger.stateVersion(), time(1),
            government, {}, LaborDayAction::SetCapacity, {{owner, capacity}}}).status, SettlementStatus::Succeeded);
        if (capacity.value()) {
            ++number;
            ASSERT_EQ(ledger.execute(EmploymentCommand{CommandId(number), hash(), ledger.stateVersion(), time(3),
                shop, owner, owner, capacity, Money(10)}).status, SettlementStatus::Succeeded);
        }
    }

    TradeCommand order(ActorId actor, Quote quote, unsigned phase, Quantity units, bool partial = false) {
        ++number;
        const auto controller = actor == buyer ? buyer : owner;
        return {CommandId(number), hash(), ledger.stateVersion(), time(phase), actor, controller,
            quote.id, quote.price_version, units, quote.unit_price.multiply(units.value()), partial};
    }
};

TEST(MerchantHandlingTest, OneLaborForFourMovementsAndOpeningListingsDoNotConsumeIt) {
    Shops shops;
    shops.staff(Quantity(1));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(4));
    const auto restock = shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(4)));
    ASSERT_EQ(restock.status, SettlementStatus::Succeeded);
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->handled, Quantity(4));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->labor_used, Quantity(1));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(0));
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.wheat_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.bread_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.other_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(4));
    EXPECT_EQ(shops.ledger.goodsBalance(shops.other, shops.bread), Quantity(5));
    EXPECT_TRUE(shops.ledger.auditConservation());
}

TEST(MerchantHandlingTest, WholeAndSplitTradesHaveIdenticalLaborAndTwoUnitsSupportFourInAndOut) {
    for (const bool split : {false, true}) {
        SCOPED_TRACE(split);
        Shops shops;
        shops.staff(Quantity(2));
        if (split) {
            for (int n = 0; n < 4; ++n) {
                ASSERT_EQ(shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(1))).status,
                          SettlementStatus::Succeeded);
            }
        } else {
            ASSERT_EQ(shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(4))).status,
                      SettlementStatus::Succeeded);
        }
        // Different products and all quotes share the actor's remaining room.
        for (const auto& quote : {shops.wheat_out, shops.bread_out}) {
            ASSERT_EQ(shops.ledger.execute(shops.order(shops.buyer, quote, 8, Quantity(2))).status,
                      SettlementStatus::Succeeded);
        }
        const auto state = shops.ledger.merchantHandling(shops.shop, 1);
        EXPECT_EQ(state->handled, Quantity(8));
        EXPECT_EQ(state->labor_used, Quantity(2));
        EXPECT_EQ(state->remaining, Quantity(0));
        EXPECT_EQ(shops.ledger.goodsBalance(shops.buyer, shops.wheat), Quantity(2));
        EXPECT_EQ(shops.ledger.goodsBalance(shops.buyer, shops.bread), Quantity(2));
        EXPECT_EQ(shops.ledger.balance(shops.actors.accountFor(shops.shop).id), Money(98));
        EXPECT_TRUE(shops.ledger.auditConservation());
    }
}

TEST(MerchantHandlingTest, FailedTradeLeavesAllFourAssetsIntactAndPartialFillIsLimitedByHandling) {
    Shops shops;
    shops.staff(Quantity(1));
    const auto order = shops.order(shops.shop, shops.wheat_in, 7, Quantity(7), true);
    const auto version = shops.ledger.stateVersion();
    shops.fail = SettlementStage::AfterDebit;
    EXPECT_THROW(shops.ledger.execute(order), std::runtime_error);
    EXPECT_EQ(shops.ledger.stateVersion(), version);
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(4));
    EXPECT_EQ(shops.ledger.availableLabor(shops.shop), Quantity(1));
    EXPECT_EQ(shops.ledger.balance(shops.actors.accountFor(shops.shop).id), Money(90));
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(0));
    EXPECT_FALSE(shops.ledger.result(order.command_id));

    shops.fail.reset();
    const auto fill = shops.ledger.execute(order);
    EXPECT_EQ(fill.status, SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(fill.reason, SettlementReason::HandlingLimit);
    EXPECT_EQ(fill.filled_quantity, Quantity(4));
    EXPECT_EQ(fill.amount, Money(20));
    EXPECT_EQ(shops.ledger.execute(order).status, SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(4));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->labor_used, Quantity(1));
    EXPECT_TRUE(shops.ledger.auditConservation());
}

TEST(MerchantHandlingTest, ConfiguredDayReservesRoomForSalesWhenRestocking) {
    const auto fixture = economy::circulation::fourPersonFixture();
    const auto& registry = fixture.registry;
    const auto actor = [&](const std::string& key) { return registry.actorByKey(key).id; };
    const auto farm = actor("farm"), merchant = actor("merchant");
    const auto wheat = fixture.settings.values().products.wheat;
    auto opening = fixture.goodsSetup();
    opening.merchant_units_per_labor = economy::circulation::merchantHandlingRules(fixture.settings);
    opening.balances.emplace(std::make_pair(farm, wheat), Quantity(4));
    auto cash = fixture.opening_cash;
    for (const auto& [person, life] : fixture.settings.values().life) {
        cash.insert_or_assign(registry.accountFor(person).id, Money(20));
    }
    auto runtime = std::make_shared<RuntimeGoods>(registry, opening, fixture.product_labels, cash, fixture.fiscal);
    std::vector<Person> people;
    for (const auto& [id, life] : fixture.settings.values().life) {
        Person person;
        person.id = id;
        person.labor_capacity = fixture.settings.firstCapacity(id).value();
        person.runtime_goods = runtime;
        people.push_back(person);
    }
    std::vector<Business> businesses;
    for (auto id : {farm, merchant}) {
        Business business;
        business.id = id;
        business.product = "小麦";
        business.price = 10;
        business.runtime_goods = runtime;
        businesses.push_back(business);
    }
    Government government;
    government.id = actor("government");
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actor("lender");
    lender.runtime_goods = runtime;
    Market market;
    market.bindGoods(runtime);
    market.registerProduct("小麦", 10);
    std::vector<TradeRoute> routes;
    economy::circulation::EmploymentCycle employment{{1, "run", std::string(64, 'a'), {0, 0}, 20,
        {{merchant, {Quantity(2), Quantity(0), Quantity(2), Money(6), Money(12)}}}, {actor("p1")}}, {}};
    const MerchantProductFacts product{wheat, Quantity(4), {}, Quantity(0), Money(0), {}, Money(5),
        {Money(1), Money(1), Money(100)}};
    economy::circulation::MerchantRestockCycle restock{1, "run", std::string(64, 'a'), {{1, 1}, {0, 0}, {0, 0}}, 20,
        {{farm, wheat, Money(5), 1}}, {{merchant, {{product}, Money(0), Money(0)}}}};
    auto wrong_history = restock;
    wrong_history.merchants.at(merchant).products.front().history.push_back({1, {}});
    EXPECT_FALSE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                             CirculationDayStages{&employment, nullptr, nullptr, nullptr, &wrong_history}));
    EXPECT_EQ(runtime->currentDay(), 0u);
    EXPECT_TRUE(runtime->incomeHistory().empty());
    runtime->beginDay(1);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&employment, nullptr, nullptr, nullptr, &restock}));
    runtime->commitDay(1);
    EXPECT_EQ(restock.results.at(merchant).secured.at(wheat), Quantity(4));
    EXPECT_EQ(restock.results.at(merchant).capacity_reserved_for_sales, Quantity(4));
    EXPECT_EQ(restock.results.at(merchant).spending, Money(20));
    EXPECT_EQ(runtime->merchantHandling(merchant, 1)->handled, Quantity(8));
    EXPECT_EQ(runtime->merchantHandling(merchant, 1)->labor_used, Quantity(2));
    EXPECT_EQ(runtime->balance(merchant, "小麦"), 0);
    const auto trades = runtime->trades();
    ASSERT_EQ(trades.size(), 5u);
    EXPECT_EQ(trades.front().time.phase, 7u);
    for (auto row = trades.begin() + 1; row != trades.end(); ++row) EXPECT_EQ(row->time.phase, 8u);
    EXPECT_TRUE(runtime->audit());
}

} // namespace
