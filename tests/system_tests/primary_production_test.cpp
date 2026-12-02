#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/primary_production.h"
#include "decision/decision_execution.h"
#include "system/simulation.h"

#include <chrono>
#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

class PrimaryProductionTest : public ::testing::Test {
protected:
    FourPersonFixture location = fourPersonFixture();
    const ActorRegistry& actors = location.registry;
    ActorId farm = actors.actorByKey("farm").id;
    ActorId merchant = actors.actorByKey("merchant").id;
    ActorId owner = actors.actorByKey("p0").id;
    ActorId gov = actors.institution(ActorKind::Government);
    ProductId wheat = location.settings.values().products.wheat;
    ProductId tools = location.settings.values().products.tools;
    std::uint64_t command = 0;
    std::uint64_t sequence = 0;

    GoodsSetup opening() const {
        auto setup = location.goodsSetup();
        setup.primary_production = primaryProductionRules(location.settings);
        setup.tools = {
            {ToolId(1), farm, tools, Quantity(20), Quantity(1), Money(0), ToolState::Stored},
            {ToolId(2), merchant, tools, Quantity(20), Quantity(20), Money(0), ToolState::Stored}};
        return setup;
    }

    GameTime time(std::uint64_t day, unsigned phase) { return GameTime(day, phase, ++sequence); }

    void begin(SettlementService& ledger, std::uint64_t day, Quantity capacity) {
        sequence = 0;
        ledger.beginDay(day);
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
            time(day, 1), gov, {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
            time(day, 1), gov, {}, LaborDayAction::SetCapacity, {{owner, capacity}}}).status, SettlementStatus::Succeeded);
    }

    void assign(SettlementService& ledger, std::uint64_t day, Quantity quantity) {
        ASSERT_EQ(ledger.execute(EmploymentCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
            time(day, 3), farm, owner, owner, quantity, Money(0)}).status, SettlementStatus::Succeeded);
    }

    void finish(SettlementService& ledger, std::uint64_t day) {
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
            time(day, 12), gov, {}, LaborDayAction::Close, {}}).status, SettlementStatus::Succeeded);
        ledger.commitDay(day);
    }

    DecisionExecution select(SettlementService& ledger, std::uint64_t day, const PrimaryProductionPlan& plan) {
        ObservationParameters parameters;
        parameters.purpose = "primary-production";
        parameters.constraints.allowed_recipes.insert(plan.recipe);
        parameters.constraints.max_quantity = plan.batches;
        std::vector<ToolId> tools;
        for (const auto& line : plan.tool_wear) tools.push_back(line.first);
        const auto request = makeDecisionRequest(actors, ledger,
            {"run", "grain-" + std::to_string(day), farm, time(day, 4), "primary",
             {std::string(64, 'a'), "traits.v1", "produce.v1", "rule.v1"}, parameters,
             {{"pass", PassAction{"no-output"}}, {"produce", ProduceAction{plan.recipe, plan.batches, plan.labor, tools}}}});
        return DecisionInvocation(request, "run").receive(actors, ledger, "run",
            {"decision.v1", request.decisionId(), request.inputHash(), "produce", ReasonCode::ProductionTarget},
            [&] { return CommandId(++command); });
    }
};

TEST_F(PrimaryProductionTest, OldToolBreaksAndNewlyAcquiredToolHelpsOnlyTomorrow) {
    const auto data = opening();
    const auto path = std::filesystem::temp_directory_path() /
        ("production-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    struct Cleanup {
        std::filesystem::path file;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove(file, ignored); }
    } cleanup{path};
    SettlementService ledger(actors, location.opening_cash, {}, data, location.fiscal);
    ledger.startJournal(std::make_shared<SettlementJournal>(path), "primary-test");
    begin(ledger, 1, Quantity(5));
    EXPECT_EQ(ledger.planPrimaryProduction(farm, 1, Quantity(2)).batches, Quantity(0));
    const auto for_sale = ledger.publishQuote(merchant, tools, Money(4), 1, 1, TradeChannel::ProducerInput, actors.storeFor(merchant));
    ASSERT_EQ(ledger.execute(TradeCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
        time(1, 2), farm, owner, for_sale.id, 1, Quantity(1), Money(4), false}).status, SettlementStatus::Succeeded);
    ASSERT_EQ(ledger.tool(ToolId(2)).owner, farm);
    assign(ledger, 1, Quantity(5));
    const auto plan = ledger.planPrimaryProduction(farm, 1, Quantity(3));
    ASSERT_EQ(plan.batches, Quantity(2));
    EXPECT_EQ(plan.labor, Quantity(3));
    ASSERT_EQ(plan.tool_wear.size(), 1u);
    EXPECT_EQ(plan.tool_wear.at(ToolId(1)), Quantity(1));
    const auto too_many = ledger.execute(PrimaryProductionCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
        time(1, 4), farm, owner, "grain", Quantity(3), Quantity(5), {ToolId(1)}});
    EXPECT_EQ(too_many.reason, SettlementReason::ProductionLimit);
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(0));
    ASSERT_EQ(select(ledger, 1, plan).receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(4));
    EXPECT_EQ(ledger.availableLabor(farm), Quantity(2));
    EXPECT_EQ(ledger.planPrimaryProduction(farm, 1, Quantity(1)).batches, Quantity(0));
    EXPECT_EQ(ledger.tool(ToolId(1)).state, ToolState::Disposed);
    EXPECT_EQ(ledger.tool(ToolId(2)).remaining_durability, Quantity(20));
    ledger.publishQuote(farm, wheat, Money(3), 1, 1, TradeChannel::Wholesale);
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(4));
    finish(ledger, 1);

    begin(ledger, 2, Quantity(1));
    assign(ledger, 2, Quantity(1));
    const auto next = ledger.planPrimaryProduction(farm, 2, Quantity(2));
    EXPECT_EQ(next.batches, Quantity(1));
    EXPECT_EQ(next.output, Quantity(2));
    ASSERT_EQ(next.tool_wear.size(), 1u);
    EXPECT_EQ(next.tool_wear.at(ToolId(2)), Quantity(1));
    ASSERT_EQ(select(ledger, 2, next).receipt.status, ReceiptStatus::Applied);
    finish(ledger, 2);
    EXPECT_EQ(ledger.tool(ToolId(2)).remaining_durability, Quantity(19));
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(6));
    const auto tools_log = ledger.toolHistory();
    EXPECT_EQ(std::count_if(tools_log.begin(), tools_log.end(), [](const ToolEntry& e) {
        return e.kind == ToolEntryKind::Broken && e.tool_id == ToolId(1);
    }), 1);
    EXPECT_TRUE(ledger.auditConservation());

    JournalReader reader(path);
    SettlementService recovered(actors, location.opening_cash, {}, data, location.fiscal);
    const auto replay = recovered.recoverJournal(reader, "primary-test");
    EXPECT_EQ(replay.last_committed_day, 2u);
    EXPECT_EQ(recovered.goodsBalance(farm, wheat), Quantity(6));
    EXPECT_EQ(recovered.tool(ToolId(2)).remaining_durability, Quantity(19));
    EXPECT_TRUE(recovered.auditConservation());
}

TEST_F(PrimaryProductionTest, ProductionFailureDoesNotPublishOutputLaborOrToolWear) {
    std::optional<SettlementStage> failure;
    SettlementService ledger(actors, location.opening_cash, [&](SettlementStage s) {
        if (s == failure) throw std::runtime_error("injected publication fault");
    }, opening(), location.fiscal);
    begin(ledger, 1, Quantity(2));
    assign(ledger, 1, Quantity(2));
    const auto before = ledger.stateVersion();
    const PrimaryProductionCommand production{CommandId(++command), std::string(64, 'c'), before, time(1, 4),
        farm, owner, "grain", Quantity(1), Quantity(1), {ToolId(1)}};
    failure = SettlementStage::AfterOutput;
    EXPECT_THROW(ledger.execute(production), std::runtime_error);
    EXPECT_EQ(ledger.stateVersion(), before);
    EXPECT_EQ(ledger.availableLabor(farm), Quantity(2));
    EXPECT_EQ(ledger.tool(ToolId(1)).remaining_durability, Quantity(1));
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(0));
    EXPECT_FALSE(ledger.result(production.command_id));
    failure.reset();
    EXPECT_EQ(ledger.execute(production).status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.execute(production).status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(2));
    EXPECT_EQ(ledger.availableLabor(farm), Quantity(1));
    const auto bypass = ledger.execute(GoodsFlowCommand{CommandId(++command), std::string(64, 'c'), ledger.stateVersion(),
        time(1, 6), farm, owner, GoodsFlowKind::Production, wheat, Quantity(100), {}});
    EXPECT_EQ(bypass.reason, SettlementReason::InvalidRequest);
    EXPECT_EQ(ledger.goodsBalance(farm, wheat), Quantity(2));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST_F(PrimaryProductionTest, SimulateDayUsesTheConfiguredPrimaryPlanAndPaidLaborBoundary) {
    auto runtime = std::make_shared<RuntimeGoods>(actors, opening(), location.product_labels,
        location.opening_cash, location.fiscal);
    std::vector<Person> people;
    for (const auto& [id, life] : location.settings.values().life) {
        Person person;
        person.id = id;
        person.runtime_goods = runtime;
        person.labor_capacity = location.settings.firstCapacity(id).value();
        people.push_back(person);
    }
    Business grain;
    grain.id = farm;
    grain.runtime_goods = runtime;
    grain.product = "小麦";
    grain.price = 5;
    grain.daily_production = 99;
    std::vector<Business> businesses{grain};
    Government government;
    government.id = gov;
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actors.institution(ActorKind::Lender);
    lender.runtime_goods = runtime;
    Market market;
    market.bindGoods(runtime);
    market.registerProduct("小麦", 5);
    std::vector<TradeRoute> routes;

    PlanningFacts facts{farm, 1, 1, Money(100), Quantity(0), Quantity(4), {}, {}, {}, {}};
    facts.available_tool_batches = Quantity(1);
    const auto plan = planProduction(location.settings, facts);
    ASSERT_EQ(plan.jobs, Quantity(3));
    EmploymentCycle work{{1, "run", std::string(64, 'a'), {0, 0}, 20,
        {{farm, employmentTarget(location.settings, plan, plan.jobs)}}, {}}, {}};
    PrimaryProductionCycle primary{1, "run", std::string(64, 'a'), {{farm, plan}}};
    auto malformed = primary;
    malformed.plans.at(farm).recipe = "wrong-recipe";
    EXPECT_FALSE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                            CirculationDayStages{&work, &malformed}));
    EXPECT_EQ(runtime->currentDay(), 0u);
    EXPECT_TRUE(runtime->laborSlots().empty());
    EXPECT_TRUE(runtime->incomeHistory().empty());
    runtime->beginDay(1);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&work, &primary}));
    runtime->commitDay(1);
    const auto& result = primary.produced.at(farm);
    EXPECT_EQ(result.output, Quantity(4));
    EXPECT_EQ(result.labor, Quantity(3));
    EXPECT_EQ(runtime->balance(farm, "小麦"), 4);
    ASSERT_TRUE(work.finished);
    EXPECT_EQ(work.finished->employers.at(farm).used, Quantity(3));
    EXPECT_EQ(runtime->tools().front().state, ToolState::Disposed);
    EXPECT_TRUE(runtime->audit());
}

} // namespace
