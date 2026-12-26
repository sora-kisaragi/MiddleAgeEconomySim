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

// This advances only the order/closing stages; the source quantities are
// controlled here so that no unrelated production or buying changes the pair.
class F8DemandHistoryTest : public testing::Test {
protected:
    ConfiguredVillage village;
    const FourPersonFixture& fixture = village.fixture();
    const ActorId farm = fixture.registry.actorByKey("farm").id;
    const ActorId other = fixture.registry.actorByKey("forest").id;
    const ActorId bakery = fixture.registry.actorByKey("bakery").id;
    const ActorId owner = *fixture.registry.actor(bakery).owner_person_id;
    const ProductId wheat = fixture.settings.values().products.wheat;
    std::shared_ptr<RuntimeGoods> goods;
    Market market;
    std::uint64_t command = 100000;
    std::uint64_t current_day = 0;

    void start(bool partial = false, bool manual = true) {
        goods.reset();
        village = ConfiguredVillage();
        current_day = 0;
        auto setup = village.goodsSetup();
        if (partial) setup.balances.emplace(std::make_pair(farm, wheat), Quantity(1));
        goods = std::make_shared<RuntimeGoods>(fixture.registry, std::move(setup), fixture.product_labels,
                                               fixture.opening_cash, fixture.fiscal);
        village.install(*goods);
        if (manual) advance();
    }

    void advance() {
        goods->beginDay(++current_day);
        goods->beginDay();
        goods->beginDecisionDay(current_day);
    }

    // Submit external commands with explicit observed versions through the
    // real settlement ledger without adding a mutable RuntimeGoods API for tests.
    SettlementService& commandLedger() {
        return const_cast<SettlementService&>(goods->ledger());
    }

    Quote quote(ActorId seller) {
        return goods->publishOffer(seller, "小麦", 2, TradeChannel::ProducerInput, current_day);
    }

    IntentId open(Quantity quantity, unsigned phase = 5) {
        return commandLedger().execute(ProductIntentCommand{CommandId(++command), std::string(64, 'a'),
            goods->ledger().stateVersion(), goods->nextDecisionTime(phase), bakery, owner,
            quantity, Money(8), quantity, wheat}).intent_id.value();
    }

    PurchaseOrderCommand attempt(IntentId intent, const Quote& offer, std::uint64_t revision,
                                 Quantity quantity = Quantity(1), Money cap = Money(8), bool partial = false,
                                 unsigned phase = 5) {
        return {CommandId(++command), std::string(64, 'a'), goods->ledger().stateVersion(),
                goods->nextDecisionTime(phase), bakery, owner, offer.id, offer.price_version,
                quantity, cap, partial, intent, revision};
    }

    // Use the real configured closing policy. Other economic stages are held
    // fixed at zero activity for this test; no dummy demand is injected.
    BusinessPlan closeAndReadPlan() {
        auto stages = village.prepare(current_day, *goods);
        std::map<ActorId, OperatingDayState> unchanged;
        for (const auto& [actor, assessment] : stages.economic.businesses) {
            unchanged.emplace(actor, assessment.previous);
        }
        stages.economic.result.emplace(EconomyDay{{}, std::move(unchanged), VillageCondition{current_day, 0, false, {}}});
        goods->closeLaborDay();
        village.close(stages, *goods, market);
        // For this phase-only fixture, the staged plan is read by the same
        // day-start path without synthesizing a full day checkpoint.
        EXPECT_TRUE(goods->audit());
        return village.prepare(current_day + 1, *goods).primary.plans.at(farm);
    }

    void runCommittedDay(const std::function<void()>& orders = [] {}) {
        std::vector<Person> people;
        std::vector<Business> businesses;
        Government government;
        LoanProvider lender;
        std::vector<TradeRoute> routes;
        village.initialize(people, businesses, government, lender, market);
        for (auto& person : people) person.runtime_goods = goods;
        for (auto& business : businesses) business.runtime_goods = goods;
        government.runtime_goods = lender.runtime_goods = goods;
        market.bindGoods(goods);
        goods->beginDay(++current_day);
        auto stages = village.prepare(current_day, *goods);
        stages.primary.plans.erase(farm);      // keep this seller's wheat empty
        stages.procurement.plans.clear();      // no unrelated wheat orders
        auto pipeline = stages.stages();
        pipeline.funding = [] {};
        pipeline.distribution = orders;
        ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
        village.close(stages, *goods, market);
        goods->commitDay(current_day);
        ASSERT_EQ(goods->ledger().lastCommittedDay(), current_day);
        EXPECT_TRUE(goods->audit());
    }
};

TEST_F(F8DemandHistoryTest, IdenticalRetryAndStaleCommandsLeaveTheActualNextDayForecastUnchanged) {
    for (const auto mode : {0, 1, 2}) {
        SCOPED_TRACE(mode);
        start();
        const auto farm_quote = quote(farm), other_quote = quote(other);
        const auto id = open(Quantity(1));
        const auto first = attempt(id, farm_quote, 1);
        const auto loss = commandLedger().execute(first);
        ASSERT_EQ(loss.reason, SettlementReason::InsufficientGoods);
        ASSERT_EQ(goods->intent(id).current_plan, loss.order_id);
        ASSERT_EQ(goods->order(*loss.order_id).planned_quantity, Quantity(1));

        const auto count = goods->orderHistory().size();
        EXPECT_EQ(commandLedger().execute(first).order_id, loss.order_id);
        EXPECT_EQ(goods->orderHistory().size(), count);
        if (mode) {
            const auto stale = commandLedger().execute(attempt(id, mode == 1 ? farm_quote : other_quote, 1));
            ASSERT_EQ(stale.reason, SettlementReason::StaleIntent);
            EXPECT_NE(stale.order_id, loss.order_id);
            EXPECT_EQ(goods->orderHistory().size(), count + 1);
        }
        EXPECT_EQ(goods->intent(id).current_plan, loss.order_id);
        EXPECT_EQ(goods->intent(id).revision, 2u);
        EXPECT_EQ(goods->intentProductDemand("小麦"), 1);
        EXPECT_EQ(goods->cash(bakery), 100);
        EXPECT_EQ(goods->cash(farm), 100);
        EXPECT_EQ(goods->balance(bakery, "小麦"), 0);
        EXPECT_EQ(goods->balance(farm, "小麦"), 0);
        EXPECT_TRUE(goods->trades().empty());
        const auto next = closeAndReadPlan();
        EXPECT_EQ(next.demand.units, Quantity(1));
        EXPECT_EQ(next.demand.days, 1);
        EXPECT_EQ(next.target_batches, Quantity(1));
    }
}

TEST_F(F8DemandHistoryTest, PartialFillKeepsTheSaleButOnlyTheValidUnfilledRemainder) {
    for (const auto mode : {0, 1, 2, 3}) {
        SCOPED_TRACE(mode);
        start(true);
        const auto farm_quote = quote(farm), other_quote = quote(other);
        const auto id = open(Quantity(2));
        const auto partial = commandLedger().execute(attempt(id, farm_quote, 1, Quantity(2), Money(8), true));
        ASSERT_EQ(partial.status, SettlementStatus::PartiallySucceeded);
        ASSERT_EQ(partial.filled_quantity, Quantity(1));
        ASSERT_EQ(goods->order(*partial.order_id).planned_quantity, Quantity(1));
        if (mode == 1) {
            ASSERT_EQ(commandLedger().execute(attempt(id, other_quote, 1)).reason, SettlementReason::StaleIntent);
        } else if (mode == 2) {
            const auto time = goods->nextDecisionTime(5);
            ASSERT_EQ(commandLedger().execute(CancelPurchaseOrderCommand{CommandId(++command), std::string(64, 'a'),
                goods->ledger().stateVersion(), time, bakery, owner, *partial.order_id}).status,
                SettlementStatus::Succeeded);
            EXPECT_FALSE(goods->intent(id).current_plan);
        } else if (mode == 3) {
            const auto moved = commandLedger().execute(attempt(id, other_quote, goods->intent(id).revision));
            ASSERT_EQ(moved.reason, SettlementReason::InsufficientGoods);
            EXPECT_EQ(goods->intent(id).current_plan, moved.order_id);
        }
        EXPECT_EQ(goods->cash(bakery), 98);
        EXPECT_EQ(goods->cash(farm), 102);
        EXPECT_EQ(goods->balance(bakery, "小麦"), 1);
        EXPECT_EQ(goods->balance(farm, "小麦"), 0);
        ASSERT_EQ(goods->trades().size(), 1u);
        EXPECT_EQ(closeAndReadPlan().demand.units, Quantity(mode < 2 ? 2 : 1));
    }
}

TEST_F(F8DemandHistoryTest, UnfundedAttemptAddsNothingAndOldIntentExpiresWithoutRewritingHistory) {
    start();
    const auto offer = quote(farm);
    const auto id = open(Quantity(2));
    const auto insufficient = commandLedger().execute(attempt(id, offer, 1, Quantity(2), Money(2)));
    ASSERT_EQ(insufficient.reason, SettlementReason::InsufficientFunds);
    // The order can afford a single unit but did not allow a partial purchase.
    ASSERT_EQ(goods->order(*insufficient.order_id).planned_quantity, Quantity(1));
    EXPECT_EQ(closeAndReadPlan().demand.units, Quantity(0));
    EXPECT_TRUE(goods->trades().empty());

    // Commit real daily checkpoints and keep the original order around
    // through the seven-day window. Day 2 attempts to use an expired intent.
    start(false, false);
    std::optional<IntentId> first;
    runCommittedDay([&] {
        const auto farm_quote = goods->ledger().findQuote(farm, wheat, 1, TradeChannel::ProducerInput).value();
        first = open(Quantity(1), 11);
        ASSERT_EQ(commandLedger().execute(attempt(*first, farm_quote, 1, Quantity(1), Money(8), false, 11)).reason,
                  SettlementReason::InsufficientGoods);
    });
    ASSERT_TRUE(first);
    ASSERT_EQ(goods->ledger().lastCommittedData().village->plans.at(farm).target_batches, Quantity(1));
    runCommittedDay([&] {
        const auto prior = goods->ledger().lastCommittedData().village->plans.at(farm).target_batches;
        const auto farm_quote = goods->ledger().findQuote(farm, wheat, 2, TradeChannel::ProducerInput).value();
        const auto expired = commandLedger().execute(attempt(*first, farm_quote, goods->intent(*first).revision,
                                                              Quantity(1), Money(8), false, 11));
        EXPECT_EQ(expired.reason, SettlementReason::ExpiredIntent);
        EXPECT_EQ(goods->ledger().lastCommittedData().village->plans.at(farm).target_batches, prior);
    });
    EXPECT_EQ(village.prepare(3, *goods).primary.plans.at(farm).demand.units, Quantity(1));
    for (std::uint64_t day = 3; day <= 8; ++day) {
        runCommittedDay();
        const auto forecast = village.prepare(day + 1, *goods).primary.plans.at(farm).demand;
        EXPECT_EQ(forecast.units, Quantity(day == 8 ? 0 : 1));
        EXPECT_EQ(forecast.days, std::min<std::uint64_t>(day, 7));
    }
}

} // namespace
