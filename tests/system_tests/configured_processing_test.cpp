#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/processing.h"
#include "circulation/primary_production.h"
#include "decision/decision_execution.h"
#include "system/simulation.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

class ConfiguredProcessingTest : public ::testing::Test {
protected:
    FourPersonFixture village = fourPersonFixture();
    const ActorRegistry& actors = village.registry;
    ActorId bakery = actors.actorByKey("bakery").id;
    ActorId worker = actors.actorByKey("p2").id;
    ActorId gov = actors.institution(ActorKind::Government);
    Products products = village.settings.values().products;
    std::uint64_t id = 0;

    GoodsSetup opening(bool assisted = false) const {
        auto data = village.goodsSetup();
        data.processing_production = processingProductionRules(village.settings);
        data.balances = {{{bakery, products.wheat}, Quantity(4)}, {{bakery, products.wood}, Quantity(1)}};
        data.book_values = {{{bakery, products.wheat}, Money(10)}, {{bakery, products.wood}, Money(3)}};
        if (assisted) data.tools = {{ToolId(1), bakery, products.tools, Quantity(20), Quantity(20), Money(20)}};
        return data;
    }

    void assign(SettlementService& ledger) {
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
            GameTime(1, 1, 1), gov, {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
            GameTime(1, 1, 2), gov, {}, LaborDayAction::SetCapacity, {{worker, Quantity(4)}}}).status,
            SettlementStatus::Succeeded);
        ASSERT_EQ(ledger.execute(EmploymentCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
            GameTime(1, 3, 3), bakery, worker, worker, Quantity(4), Money(12)}).status, SettlementStatus::Succeeded);
    }

    DecisionExecution run(SettlementService& ledger, const DatedProductionPlan& plan) {
        ObservationParameters parameters;
        parameters.purpose = "processing";
        parameters.constraints.allowed_recipes.insert("bread");
        parameters.constraints.max_quantity = Quantity(2);
        std::vector<ToolId> tools;
        for (const auto& [tool, wear] : plan.tool_wear) tools.push_back(tool);
        const auto request = makeDecisionRequest(actors, ledger,
            {"run", "d1.p6.bakery.r1", bakery, GameTime(1, 6, 10), "processing",
             {std::string(64, 'a'), "traits.v1", "processing.v1", "rule.v1"}, parameters,
             {{"pass", PassAction{"no-bread"}}, {"bread", ProduceAction{"bread", plan.batches, plan.labor, tools}}}});
        return DecisionInvocation(request, "run").receive(actors, ledger, "run",
            {"decision.v1", request.decisionId(), request.inputHash(), "bread", ReasonCode::ProductionTarget},
            [&] { return CommandId(++id); });
    }
};

TEST_F(ConfiguredProcessingTest, MaterialShortageShrinksOneBatchAndRetainsRemainingStockAndLabor) {
    SettlementService ledger(actors, village.opening_cash, {}, opening(), village.fiscal);
    assign(ledger);
    const auto plan = ledger.planProcessingProduction(bakery, 1, Quantity(2));
    ASSERT_EQ(plan.batches, Quantity(1));
    EXPECT_EQ(plan.labor, Quantity(2));
    EXPECT_EQ(plan.output, Quantity(2));
    const auto invalid = ledger.execute(PlannedProductionCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 6, 4), bakery, worker, "bread", Quantity(2), Quantity(4), {}});
    EXPECT_EQ(invalid.reason, SettlementReason::InsufficientGoods);
    EXPECT_EQ(ledger.goodsBalance(bakery, products.wheat), Quantity(4));
    EXPECT_EQ(ledger.goodsBalance(bakery, products.wood), Quantity(1));
    EXPECT_EQ(ledger.availableLabor(bakery), Quantity(4));
    ASSERT_EQ(run(ledger, plan).receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(bakery, products.bread), Quantity(2));
    EXPECT_EQ(ledger.goodsBalance(bakery, products.wheat), Quantity(2));
    EXPECT_EQ(ledger.goodsBalance(bakery, products.wood), Quantity(0));
    EXPECT_EQ(ledger.availableLabor(bakery), Quantity(2));
    EXPECT_EQ(ledger.inventoryBookValue(bakery, products.bread), Money(8));
    EXPECT_EQ(ledger.inventoryBookValue(bakery, products.wheat), Money(5));
    EXPECT_EQ(ledger.inventoryBookValue(bakery, products.wood), Money(0));
    EXPECT_EQ(ledger.accounting(bakery).wages, Money(12));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST_F(ConfiguredProcessingTest, ToolWearAndWagesStayInExpenseAndAnOutputFaultRollsEverythingBack) {
    std::optional<SettlementStage> fault;
    SettlementService ledger(actors, village.opening_cash, [&](SettlementStage stage) {
        if (fault == stage) throw std::runtime_error("injected phase 6 failure");
    }, opening(true), village.fiscal);
    assign(ledger);
    const auto before = ledger.stateVersion();
    const PlannedProductionCommand order{CommandId(++id), std::string(64, 'a'), before, GameTime(1, 6, 4),
        bakery, worker, "bread", Quantity(1), Quantity(1), {ToolId(1)}};
    fault = SettlementStage::AfterOutput;
    EXPECT_THROW(ledger.execute(order), std::runtime_error);
    EXPECT_EQ(ledger.stateVersion(), before);
    EXPECT_EQ(ledger.goodsBalance(bakery, products.wheat), Quantity(4));
    EXPECT_EQ(ledger.goodsBalance(bakery, products.bread), Quantity(0));
    EXPECT_EQ(ledger.availableLabor(bakery), Quantity(4));
    EXPECT_EQ(ledger.tool(ToolId(1)).state, ToolState::Stored);
    EXPECT_EQ(ledger.tool(ToolId(1)).remaining_durability, Quantity(20));
    EXPECT_FALSE(ledger.result(order.command_id));
    fault.reset();
    ASSERT_EQ(ledger.execute(order).status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.tool(ToolId(1)).remaining_durability, Quantity(19));
    EXPECT_EQ(ledger.accounting(bakery).wear, Money(1));
    EXPECT_EQ(ledger.accounting(bakery).wages, Money(12));
    EXPECT_EQ(ledger.inventoryBookValue(bakery, products.bread), Money(8));
    EXPECT_EQ(ledger.availableLabor(bakery), Quantity(3));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST_F(ConfiguredProcessingTest, DailyPhaseSixUsesConfiguredProcessingAndNoPhaseFourOutput) {
    auto runtime = std::make_shared<RuntimeGoods>(actors, opening(), village.product_labels,
        village.opening_cash, village.fiscal);
    std::vector<Person> people;
    for (const auto& [id, life] : village.settings.values().life) {
        Person person;
        person.id = id;
        person.labor_capacity = village.settings.firstCapacity(id).value();
        person.runtime_goods = runtime;
        people.push_back(person);
    }
    Business bakery_business;
    bakery_business.id = bakery;
    bakery_business.runtime_goods = runtime;
    bakery_business.product = "パン";
    bakery_business.price = 10;
    bakery_business.daily_production = 99;
    std::vector<Business> businesses{bakery_business};
    Government government;
    government.id = gov;
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actors.institution(ActorKind::Lender);
    lender.runtime_goods = runtime;
    Market market;
    market.bindGoods(runtime);
    market.registerProduct("パン", 10);
    std::vector<TradeRoute> routes;
    const BusinessPlan operation{bakery, 1, 1, "bread", {Quantity(4), 1}, Quantity(4), Quantity(2), Quantity(2),
        Quantity(4), {{products.wheat, Quantity(4)}, {products.wood, Quantity(2)}}, {},
        {Money(12), Money(0), Money(0), Money(0), Money(0)}, Money(6), {}};
    EmploymentCycle employment{{1, "run", std::string(64, 'a'), {0, 0}, 20,
        {{bakery, employmentTarget(village.settings, operation, Quantity(4))}}, {}}, {}};
    ProcessingCycle processing{1, "run", std::string(64, 'a'), {{bakery, operation}}};
    PrimaryProductionCycle unrelated{1, "other-run", std::string(64, 'b'), {}};
    EXPECT_FALSE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                             CirculationDayStages{nullptr, &unrelated, nullptr, &processing}));
    EXPECT_EQ(runtime->currentDay(), 0u);
    EXPECT_TRUE(runtime->laborSlots().empty());
    EXPECT_TRUE(runtime->incomeHistory().empty());

    auto huge = opening();
    huge.balances.emplace(std::make_pair(bakery, products.bread), Quantity(std::numeric_limits<int>::max() - 1));
    auto overflow = std::make_shared<RuntimeGoods>(actors, huge, village.product_labels,
        village.opening_cash, village.fiscal);
    for (auto& person : people) person.runtime_goods = overflow;
    businesses.front().runtime_goods = overflow;
    government.runtime_goods = overflow;
    lender.runtime_goods = overflow;
    Market huge_market;
    huge_market.bindGoods(overflow);
    huge_market.registerProduct("パン", 10);
    EXPECT_FALSE(simulateDay(people, businesses, huge_market, government, lender, routes, nullptr,
                             CirculationDayStages{&employment, nullptr, nullptr, &processing}));
    EXPECT_EQ(overflow->currentDay(), 0u);
    EXPECT_TRUE(overflow->laborSlots().empty());
    EXPECT_EQ(overflow->balance(bakery, "小麦"), 4);
    EXPECT_TRUE(overflow->incomeHistory().empty());
    for (auto& person : people) person.runtime_goods = runtime;
    businesses.front().runtime_goods = runtime;
    government.runtime_goods = runtime;
    lender.runtime_goods = runtime;

    runtime->beginDay(1);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&employment, nullptr, nullptr, &processing}));
    runtime->commitDay(1);
    EXPECT_EQ(processing.produced.at(bakery).batches, Quantity(1));
    EXPECT_EQ(processing.produced.at(bakery).labor, Quantity(2));
    ASSERT_TRUE(employment.finished);
    EXPECT_EQ(employment.finished->employers.at(bakery).expired, Quantity(2));
    const auto produced = runtime->history();
    EXPECT_EQ(std::count_if(produced.begin(), produced.end(), [](const GoodsEntry& entry) {
        return entry.kind == GoodsEntryKind::Production && entry.time.phase == 6;
    }), 1);
    EXPECT_EQ(std::count_if(produced.begin(), produced.end(), [](const GoodsEntry& entry) {
        return entry.kind == GoodsEntryKind::Production && entry.time.phase == 4;
    }), 0);
    EXPECT_TRUE(runtime->audit());
}

TEST_F(ConfiguredProcessingTest, NewToolsHaveMaterialBasisAndBecomeUsableTheFollowingDay) {
    const auto forest = actors.actorByKey("forest").id;
    const auto owner = actors.actorByKey("p1").id;
    auto data = village.goodsSetup();
    data.processing_production.emplace(forest, DatedProductionRule{"tool", products.tools, products.tools,
        Quantity(2), Quantity(1), Quantity(2), Quantity(1), Quantity(1), 1, 1});
    data.balances.emplace(std::make_pair(forest, products.wood), Quantity(2));
    data.book_values.emplace(std::make_pair(forest, products.wood), Money(7));
    SettlementService ledger(actors, village.opening_cash, {}, data, village.fiscal);
    const auto labor = [&](std::uint64_t day, std::uint64_t sequence, LaborDayAction action,
                           std::map<ActorId, Quantity> capacity = {}) {
        return ledger.execute(LaborDayCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
            GameTime(day, action == LaborDayAction::Close ? 12 : 1, sequence), gov, {}, action, std::move(capacity)});
    };
    ledger.beginDay(1);
    ASSERT_EQ(labor(1, 1, LaborDayAction::Advance).status, SettlementStatus::Succeeded);
    ASSERT_EQ(labor(1, 2, LaborDayAction::SetCapacity, {{owner, Quantity(2)}}).status, SettlementStatus::Succeeded);
    ASSERT_EQ(ledger.execute(EmploymentCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 3, 3), forest, owner, owner, Quantity(2), Money(0)}).status, SettlementStatus::Succeeded);
    ASSERT_EQ(ledger.execute(PlannedProductionCommand{CommandId(++id), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 6, 4), forest, owner, "tool", Quantity(1), Quantity(2), {}}).status, SettlementStatus::Succeeded);
    const auto tool = ledger.tool(ToolId(1));
    EXPECT_EQ(tool.book_value, Money(7));
    EXPECT_EQ(tool.remaining_durability, Quantity(20));
    EXPECT_TRUE(ledger.productionTools(forest, products.tools, 1, 1, 1).empty());
    EXPECT_EQ(ledger.inventoryBookValue(forest, products.wood), Money(0));
    ASSERT_EQ(labor(1, 5, LaborDayAction::Close).status, SettlementStatus::Succeeded);
    ledger.commitDay(1);
    ledger.beginDay(2);
    ASSERT_EQ(labor(2, 1, LaborDayAction::Advance).status, SettlementStatus::Succeeded);
    const auto tomorrow = ledger.productionTools(forest, products.tools, 2, 1, 1);
    ASSERT_EQ(tomorrow.size(), 1u);
    EXPECT_EQ(tomorrow.front().id, tool.id);
    EXPECT_TRUE(ledger.auditConservation());
}

} // namespace
