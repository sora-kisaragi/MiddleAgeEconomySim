#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/input_procurement.h"
#include "core/runtime_goods.h"
#include "system/simulation.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

struct ProcurementFixture {
    FourPersonFixture village = fourPersonFixture();
    const ActorRegistry& registry = village.registry;
    const ActorId farm = id("farm"), forest = id("forest"), bakery = id("bakery"), merchant = id("merchant");
    const ActorId worker = id("p2");
    const Products products = village.settings.values().products;
    const ValidatedSettings settings = procurementSettings();
    RuntimeGoods ledger{registry, opening(), village.product_labels, village.opening_cash, village.fiscal};

    ActorId id(const std::string& key) const { return registry.actorByKey(key).id; }

    ValidatedSettings procurementSettings() const {
        auto values = village.settings.values();
        values.producers.at(bakery).procurement.at(products.wood).insert(ProcurementRoute::Merchant);
        values.producers.at(bakery).procurement.emplace(products.tools, std::set{ProcurementRoute::Merchant});
        return validateSettings(registry, values);
    }

    GoodsSetup opening() const {
        auto setup = village.goodsSetup();
        setup.balances = {{{farm, products.wheat}, Quantity(4)}, {{forest, products.wood}, Quantity(2)},
                          {{farm, products.wood}, Quantity(2)}, {{merchant, products.wheat}, Quantity(2)}};
        setup.tools = {{ToolId(1), merchant, products.tools, Quantity(20), Quantity(20), Money(0)}};
        return setup;
    }

    ProcurementCycle cycle(std::size_t maximum_orders, Money tool_budget) const {
        const BusinessPlan operation{bakery, 1, 1, "bread", {Quantity(4), 1}, Quantity(4),
            Quantity(2), Quantity(2), Quantity(4), {{products.wheat, Quantity(4)}, {products.wood, Quantity(2)}},
            {}, {Money(12), Money(10), tool_budget, Money(0), Money(0)}, Money(5), {}};
        return ProcurementCycle{1, "run", std::string(64, 'a'), settings, maximum_orders,
            {{farm, products.wheat, Money(2), 1}, {forest, products.wood, Money(1), 1},
             {merchant, products.wood, Money(1), 1}, {merchant, products.wheat, Money(1), 1},
             {merchant, products.tools, Money(5), 1}},
            {{bakery, {operation, Quantity(1)}}}};
    }

    void begin(const ProcurementCycle& cycle, Quantity labor) {
        ledger.validateProcurementCycle(cycle, 1, {farm, forest, bakery, merchant});
        ledger.beginDay(1);
        ledger.beginDay();
        ASSERT_TRUE(ledger.startLaborDay({{worker, Quantity(8)}}));
        ledger.openProcurementQuotes(cycle);
        ASSERT_TRUE(ledger.ownerWork(bakery, labor.value(), 3));
    }
};

TEST(InputProcurementTest, ReusesProductsAndBudgetsAfterAnOrderAndDoesNotSpendOnFutureStock) {
    ProcurementFixture f;
    auto cycle = f.cycle(1, Money(5));
    f.begin(cycle, Quantity(4));
    const auto first = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(first.planned_batches, Quantity(2));
    EXPECT_EQ(first.batches_with_materials, Quantity(0));
    EXPECT_EQ(first.material_spending, Money(8));
    EXPECT_TRUE(first.search_limit_reached);
    ASSERT_EQ(first.intents.size(), 2u);
    EXPECT_EQ(f.ledger.balance(f.bakery, "小麦"), 4);
    EXPECT_EQ(f.ledger.balance(f.bakery, "木材"), 0);

    ASSERT_TRUE(f.ledger.move(f.forest, "木材", 2, GoodsFlowKind::Disposal, {}, 5));
    auto retry = f.cycle(5, Money(4));
    const auto repeated = f.ledger.procureInputs(retry, retry.plans.at(f.bakery));
    EXPECT_EQ(repeated.intents, first.intents);
    EXPECT_EQ(repeated.material_spending, Money(8));
    EXPECT_EQ(repeated.tool_spending, Money(0));
    EXPECT_EQ(repeated.batches_with_materials, Quantity(0));
    EXPECT_EQ(f.ledger.balance(f.bakery, "小麦"), 4);
    EXPECT_EQ(f.ledger.balance(f.bakery, "木材"), 0);
    ASSERT_EQ(f.ledger.trades().size(), 1u);
    EXPECT_EQ(f.ledger.trades().front().time.phase, 5u);
    ASSERT_TRUE(f.ledger.move(f.farm, "木材", 2, GoodsFlowKind::Transfer, f.merchant, 7));
    EXPECT_EQ(f.ledger.balance(f.merchant, "木材"), 2);
    EXPECT_EQ(f.ledger.balance(f.bakery, "木材"), 0);
    EXPECT_TRUE(f.ledger.audit());
}

TEST(InputProcurementTest, ShrinksToPaidLaborAndPurchasesOnlyACompleteMaterialSet) {
    ProcurementFixture f;
    const auto cycle = f.cycle(5, Money(4));
    f.begin(cycle, Quantity(2));
    const auto result = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(result.batches_with_labor, Quantity(1));
    EXPECT_EQ(result.planned_batches, Quantity(1));
    EXPECT_EQ(result.batches_with_materials, Quantity(1));
    EXPECT_EQ(result.material_spending, Money(5));
    EXPECT_EQ(result.tool_spending, Money(0));
    EXPECT_EQ(result.orders, 2u);
    EXPECT_EQ(f.ledger.balance(f.bakery, "小麦"), 2);
    EXPECT_EQ(f.ledger.balance(f.bakery, "木材"), 1);
    EXPECT_EQ(f.ledger.balance(f.bakery, "道具"), 0);
    ASSERT_EQ(f.ledger.trades().size(), 2u);
    for (const auto& trade : f.ledger.trades()) {
        EXPECT_EQ(trade.time.phase, 5u);
        EXPECT_NE(trade.seller, f.merchant);
    }
    EXPECT_TRUE(f.ledger.process(f.bakery, "bread", 1));
    EXPECT_EQ(f.ledger.balance(f.bakery, "パン"), 2);
    EXPECT_TRUE(f.ledger.audit());
}

TEST(InputProcurementTest, BuysRenewalOnlyFromTheToolBudgetAndCannotReuseItAsCurrentLabor) {
    ProcurementFixture f;
    const auto cycle = f.cycle(5, Money(5));
    f.begin(cycle, Quantity(2));
    const auto result = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(result.batches_with_labor, Quantity(1));
    EXPECT_EQ(result.batches_with_materials, Quantity(1));
    EXPECT_EQ(result.material_spending, Money(5));
    EXPECT_EQ(result.tool_spending, Money(5));
    ASSERT_TRUE(result.intents.count(f.products.tools));
    EXPECT_EQ(f.ledger.balance(f.bakery, "道具"), 1);
    const auto repeated = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(repeated.batches_with_labor, Quantity(1));
    EXPECT_EQ(repeated.tool_spending, Money(5));
    EXPECT_EQ(repeated.orders, 0u);
    EXPECT_EQ(repeated.intents, result.intents);
    EXPECT_TRUE(f.ledger.audit());
}

TEST(InputProcurementTest, ConfiguredSimulateDayBuysThroughTheRealFifthStage) {
    ProcurementFixture f;
    auto runtime = std::make_shared<RuntimeGoods>(f.registry, f.opening(), f.village.product_labels,
        f.village.opening_cash, f.village.fiscal);
    std::vector<Person> people;
    for (const auto& [id, life] : f.settings.values().life) {
        Person person;
        person.id = id;
        person.runtime_goods = runtime;
        person.labor_capacity = f.settings.firstCapacity(id).value();
        people.push_back(person);
    }
    const std::map<ActorId, std::string> labels{{f.farm, "小麦"}, {f.forest, "木材"}, {f.bakery, "パン"}, {f.merchant, "道具"}};
    std::vector<Business> businesses;
    Market market;
    market.bindGoods(runtime);
    for (const auto& [id, label] : labels) {
        Business business;
        business.id = id;
        business.runtime_goods = runtime;
        business.product = label;
        business.price = 10;
        businesses.push_back(business);
        market.registerProduct(label, 10);
    }
    Government government;
    government.id = f.registry.institution(ActorKind::Government);
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = f.registry.institution(ActorKind::Lender);
    lender.runtime_goods = runtime;
    std::vector<TradeRoute> routes;
    auto cycle = f.cycle(5, Money(5));
    EmploymentCycle work{{1, "run", std::string(64, 'a'), {0, 0}, 20,
        {{f.bakery, employmentTarget(f.settings, cycle.plans.at(f.bakery).operation, Quantity(4))}}, {}}, {}};
    runtime->beginDay(1);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&work, nullptr, &cycle}));
    runtime->commitDay(1);
    const auto& purchased = cycle.results.at(f.bakery);
    EXPECT_EQ(purchased.batches_with_materials, Quantity(2));
    EXPECT_EQ(purchased.material_spending, Money(10));
    EXPECT_EQ(purchased.tool_spending, Money(5));
    for (const auto& trade : runtime->trades()) {
        EXPECT_EQ(trade.time.phase, 5u);
        if (trade.product == f.products.wheat) EXPECT_EQ(trade.seller, f.farm);
    }
    EXPECT_EQ(runtime->balance(f.merchant, "小麦"), 2);
    EXPECT_TRUE(runtime->audit());
}

TEST(InputProcurementTest, LaterMaterialIntentDoesNotReapplyEarlierSpending) {
    ProcurementFixture f;
    auto cycle = f.cycle(1, Money(0));
    f.begin(cycle, Quantity(4));
    ASSERT_TRUE(f.ledger.move(f.farm, "木材", 2, GoodsFlowKind::Transfer, f.bakery, 5));
    const auto first = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    ASSERT_EQ(first.material_spending, Money(8));
    ASSERT_EQ(first.intents.size(), 1u);
    ASSERT_TRUE(f.ledger.move(f.bakery, "木材", 2, GoodsFlowKind::Disposal, {}, 5));
    cycle.maximum_orders_per_business = 5;
    const auto second = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(second.material_spending, Money(10));
    EXPECT_EQ(second.batches_with_materials, Quantity(2));
    EXPECT_EQ(second.intents.at(f.products.wheat), first.intents.at(f.products.wheat));

    ASSERT_TRUE(f.ledger.move(f.bakery, "小麦", 1, GoodsFlowKind::Disposal, {}, 5));
    const auto third = f.ledger.procureInputs(cycle, cycle.plans.at(f.bakery));
    EXPECT_EQ(third.batches_with_materials, Quantity(1));
    EXPECT_EQ(third.material_spending, Money(10));
    EXPECT_EQ(third.intents, second.intents);
    EXPECT_EQ(third.orders, 0u);
    EXPECT_EQ(f.ledger.balance(f.bakery, "小麦"), 3);
    EXPECT_TRUE(f.ledger.audit());
}

} // namespace
