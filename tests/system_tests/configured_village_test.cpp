#include "circulation/configured_village.h"
#include "core/runtime_goods.h"

#include <chrono>
#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

TEST(ConfiguredVillageTest, ActualStagesAndTomorrowStateAreCommittedAndReplayTogether) {
    ConfiguredVillage village;
    const auto& fixture = village.fixture();
    auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                                 fixture.opening_cash, fixture.fiscal);
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    village.initialize(people, businesses, government, lender, market);
    village.install(*runtime);
    government.runtime_goods = lender.runtime_goods = runtime;
    for (auto& person : people) person.runtime_goods = runtime;
    for (auto& business : businesses) business.runtime_goods = runtime;
    market.bindGoods(runtime);
    const auto path = std::filesystem::temp_directory_path() /
        ("village-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".bin");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    runtime->startJournal(std::make_shared<SettlementJournal>(path), "village-fixture");

    std::optional<CommittedVillageData> expected_quotes;
    std::vector<TradeRoute> routes;
    for (std::uint64_t day = 1; day <= 3; ++day) {
        runtime->beginDay(day);
        auto stages = village.prepare(day, *runtime);
        auto pipeline = stages.stages();
        pipeline.funding = [&] { village.fund(day, *runtime, lender); };
        pipeline.distribution = [&] { village.distribute(day, *runtime); };
        ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
        EXPECT_TRUE(runtime->ledger().committedDecisionDay(day).empty());

        if (expected_quotes) {
            for (const auto& row : expected_quotes->prices) {
                const auto actual = runtime->ledger().findQuote(row.seller, row.product, day, row.channel);
                ASSERT_TRUE(actual);
                EXPECT_EQ(actual->unit_price, row.price);
            }
        }
        village.close(stages, *runtime, market);
        runtime->commitDay(day);
        ASSERT_EQ(runtime->ledger().lastCommittedDay(), day);
        const auto& closing = runtime->ledger().lastCommittedData();
        ASSERT_TRUE(closing.village);
        ASSERT_TRUE(closing.economy);
        EXPECT_EQ(closing.life.size(), people.size());
        EXPECT_EQ(closing.village->effective_day, day + 1);
        EXPECT_EQ(closing.village->plans.size(), 3u);
        EXPECT_EQ(closing.village->shops.size(), 1u);
        EXPECT_EQ(closing.village->prices.size(), 4u);
        for (const auto& [actor, plan] : closing.village->plans) {
            const auto allocation = plan.wages.add(plan.materials).add(plan.tools).add(plan.purchases).add(plan.reserve);
            EXPECT_LE(allocation.value(), runtime->cash(actor));
        }
        expected_quotes = closing.village;
        EXPECT_EQ(runtime->totalCash(), 500);
        EXPECT_TRUE(runtime->audit());

        std::vector<bool> tomorrow;
        bool search_ended = false;
        auto prior = 0U;
        for (const auto& decision : runtime->ledger().committedDecisionDay(day)) {
            EXPECT_GE(decision.time.phase, prior);
            prior = decision.time.phase;
            search_ended |= decision.time.phase == 8 && decision.kind == DecisionTraceKind::SearchEnd;
            if (decision.time.phase == 3 && decision.kind == DecisionTraceKind::Result &&
                decision.candidate_id == "take-job") {
                EXPECT_EQ(decision.outcome, "APPLIED");
                EXPECT_TRUE(decision.command);
            }
            if (decision.time.phase == 12 && decision.kind == DecisionTraceKind::Result) {
                tomorrow.push_back(decision.decision_id.find("tomorrow-price") != std::string::npos);
            }
        }
        EXPECT_TRUE(search_ended);
        ASSERT_EQ(tomorrow.size(), 8u);
        EXPECT_EQ(tomorrow, (std::vector<bool>{true, true, true, true, false, false, false, false}));
    }

    std::set<unsigned> trade_phases;
    for (const auto& trade : runtime->trades()) trade_phases.insert(trade.time.phase);
    EXPECT_EQ(trade_phases, (std::set<unsigned>{5, 7, 8}));
    RuntimeGoods recovered(fixture.registry, village.goodsSetup(), fixture.product_labels, fixture.opening_cash, fixture.fiscal);
    JournalReader reader(path);
    const auto replay = recovered.recoverJournal(reader, "village-fixture");
    EXPECT_EQ(replay.last_committed_day, 3u);
    EXPECT_FALSE(replay.incomplete_day);
    ASSERT_TRUE(replay.last_day_data->village);
    EXPECT_EQ(replay.last_day_data->village->effective_day, 4u);
    EXPECT_EQ(recovered.trades().size(), runtime->trades().size());
    EXPECT_EQ(recovered.ledger().committedDecisionDay(2).size(), runtime->ledger().committedDecisionDay(2).size());
}

TEST(ConfiguredVillageTest, FourPersonAccountingFixtureMatchesEveryOpeningAndClosingAccount) {
    ConfiguredVillage village(Money(0));
    const auto& fixture = village.fixture();
    auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                                 fixture.opening_cash, fixture.fiscal);
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    village.initialize(people, businesses, government, lender, market);
    village.install(*runtime);
    government.runtime_goods = lender.runtime_goods = runtime;
    for (auto& person : people) person.runtime_goods = runtime;
    for (auto& business : businesses) business.runtime_goods = runtime;
    market.bindGoods(runtime);

    runtime->beginDay(1);
    auto stages = village.prepare(1, *runtime);
    const auto actor = [&](const char* key) { return fixture.registry.actorByKey(key).id; };
    stages.employment.plan.allowed_employers = {
        {actor("p0"), {actor("forest")}}, {actor("p1"), {actor("farm")}},
        {actor("p2"), {actor("merchant")}}, {actor("p3"), {actor("bakery")}}};
    auto pipeline = stages.stages();
    pipeline.funding = [&] { village.fund(1, *runtime, lender); };
    pipeline.distribution = [&] { village.distribute(1, *runtime); };
    std::vector<TradeRoute> routes;
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
    village.close(stages, *runtime, market);
    runtime->commitDay(1);
    EXPECT_EQ(runtime->totalCash(), fixture.cash_total.value());
    EXPECT_TRUE(runtime->audit());
    for (const auto& [id, expected] : fixture.closing_cash) EXPECT_EQ(runtime->cash(id), expected.value());
    for (const auto& [id, expected] : fixture.profit) EXPECT_EQ(runtime->accounting(id).profit, expected);
    for (const auto& person : people) {
        EXPECT_EQ(runtime->incomeTax(*person.id).tax, Money(1));
        EXPECT_EQ(stages.households.meals.at(*person.id).record.fulfilled, Quantity(2));
        EXPECT_EQ(stages.households.meals.at(*person.id).record.capacity_next_day, Quantity(8));
    }
    EXPECT_EQ(runtime->trades().size(), 7u);
}

} // namespace
