#include "decision/decision_driver.h"

#include <chrono>
#include <gtest/gtest.h>

using namespace economy;

namespace {

struct TempJournal {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("driver-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    ~TempJournal() { std::error_code error; std::filesystem::remove(path, error); }
};

class Pick final : public IDecisionPolicy {
public:
    explicit Pick(std::function<std::string(const DecisionRequest&)> choose) : choose_(std::move(choose)) {}
    DecisionResponse decide(const DecisionRequest& request) const override {
        return {"decision.v1", request.decisionId(), request.inputHash(), choose_(request), ReasonCode::FoodPriority};
    }
private:
    std::function<std::string(const DecisionRequest&)> choose_;
};

struct MarketRun {
    ActorRegistry actors = ActorRegistry::fromSpecs({
        {"buyer", "買い手", ActorKind::Person}, {"owner", "店主", ActorKind::Person},
        {"empty", "品切れ", ActorKind::Business, "owner", true},
        {"small", "小店", ActorKind::Business, "owner", true},
        {"last", "最後の店", ActorKind::Business, "owner", true},
        {"gov", "政府", ActorKind::Government}, {"bank", "金貸", ActorKind::Lender}}, 172);
    ActorId buyer = actor("buyer"), owner = actor("owner"), government = actor("gov");
    ProductId wheat{1};
    std::uint64_t day = 1, sequence = 0, command = 0;
    SettlementService ledger{actors, {{actors.accountFor(buyer).id, Money(20)}}, {}, goods()};
    DecisionDriver driver{actors, ledger, {"run-one", {std::string(64, 'a'), "traits.v1", "candidates.v1", "rules.v1"}},
        [&](std::uint64_t expected, unsigned phase) {
            if (expected != day) throw std::logic_error("test clock used on wrong day");
            return next(phase);
        }, [&] { return id(); }};

    ActorId actor(const std::string& key) const { return actors.actorByKey(key).id; }
    CommandId id() { return CommandId(++command); }
    GameTime next(unsigned phase) { return GameTime(day, phase, ++sequence); }
    GoodsSetup goods() const {
        GoodsSetup opening;
        opening.products.insert(wheat);
        opening.food_units.emplace(wheat, Quantity(1));
        opening.balances.emplace(std::make_pair(actor("small"), wheat), Quantity(1));
        opening.balances.emplace(std::make_pair(actor("last"), wheat), Quantity(4));
        return opening;
    }

    void start(std::uint64_t d) {
        day = d;
        sequence = 0;
        ledger.beginDay(day);
        driver.beginDay(day);
        EXPECT_EQ(ledger.execute(LaborDayCommand{id(), std::string(64, 'a'), ledger.stateVersion(), next(1),
            government, {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
    }

    void finish() {
        EXPECT_EQ(ledger.execute(LaborDayCommand{id(), std::string(64, 'a'), ledger.stateVersion(), next(12),
            government, {}, LaborDayAction::Close, {}}).status, SettlementStatus::Succeeded);
        ledger.commitDay(day);
    }

    ObservationParameters openFood() {
        for (const auto& [seller, price] : std::map<std::string, std::int64_t>{{"empty", 1}, {"small", 2}, {"last", 3}}) {
            const auto store = actor(seller);
            ledger.publishQuote(store, wheat, Money(price), day, 1, TradeChannel::Retail, actors.storeFor(store));
        }
        const auto result = ledger.execute(FoodIntentCommand{id(), std::string(64, 'a'), ledger.stateVersion(), next(8),
            buyer, buyer, Quantity(3), Money(12), Quantity(3)});
        if (!result.intent_id) throw std::logic_error("test food intent did not open");
        ObservationParameters input;
        input.purpose = "food";
        input.existing_intent = result.intent_id;
        input.life_capacity = Quantity(8);
        input.constraints.max_quantity = Quantity(3);
        input.constraints.max_amount = Money(12);
        input.constraints.channels = {TradeChannel::Retail};
        driver.enterPhase(8, {buyer});
        return input;
    }
};

std::vector<Candidate> orderChoices(const Observation& observation) {
    std::vector<Candidate> result{{"pass", PassAction{"wait"}}};
    const auto best = std::min_element(observation.quotes.begin(), observation.quotes.end(),
        [](const ObservedQuote& lhs, const ObservedQuote& rhs) {
            return lhs.quote.unit_price.value() < rhs.quote.unit_price.value();
        });
    if (best == observation.quotes.end()) return result;
    const auto budget = observation.objective.budget.subtract(observation.objective.spent);
    result.push_back({"buy", PlaceOrderAction{*observation.objective.intent, best->quote.id,
        observation.objective.remaining, budget, true}});
    return result;
}

TEST(DecisionDriverTest, RejectionThenPartialRetainOneIntentAndReplayTheCommittedChoices) {
    TempJournal journal;
    MarketRun first;
    first.ledger.startJournal(std::make_shared<SettlementJournal>(journal.path), "driver");
    first.start(1);
    const auto input = first.openFood();
    std::vector<std::string> hashes;
    const Pick policy([&](const DecisionRequest& request) {
        const auto& details = *request.details();
        hashes.push_back(request.inputHash());
        EXPECT_EQ(details.observation.objective.intent, input.existing_intent);
        if (hashes.size() == 2) {
            EXPECT_TRUE(details.previous_result.has_value());
            if (details.previous_result) EXPECT_EQ(details.previous_result->status, ReceiptStatus::Rejected);
        }
        if (hashes.size() == 3) {
            EXPECT_TRUE(details.previous_result.has_value());
            if (details.previous_result) EXPECT_EQ(details.previous_result->status, ReceiptStatus::Partial);
            EXPECT_EQ(details.observation.objective.remaining, Quantity(2));
            EXPECT_EQ(details.observation.objective.spent, Money(2));
        }
        return "buy";
    });
    const auto outcome = first.driver.search(first.buyer, "food", input, orderChoices, policy);
    EXPECT_EQ(outcome.stop, SearchStop::Filled);
    ASSERT_EQ(outcome.attempts.size(), 3u);
    EXPECT_EQ(outcome.attempts[0].receipt.status, ReceiptStatus::Rejected);
    EXPECT_EQ(outcome.attempts[1].receipt.status, ReceiptStatus::Partial);
    EXPECT_EQ(outcome.attempts[2].receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(outcome.intent.spent, Money(8));
    EXPECT_TRUE(first.ledger.decisionTraces().empty());
    first.finish();
    const auto traces = first.ledger.decisionTraces();
    ASSERT_EQ(traces.size(), 7u);
    EXPECT_EQ(traces[1].command, outcome.attempts[0].receipt.command);
    EXPECT_EQ(traces[3].outcome, "PARTIAL");
    EXPECT_EQ(traces.back().outcome, "FILLED");

    MarketRun recovered;
    JournalReader reader(journal.path);
    EXPECT_EQ(recovered.ledger.recoverJournal(reader, "driver").last_committed_day, 1u);
    ASSERT_EQ(recovered.ledger.decisionTraces().size(), traces.size());
    EXPECT_EQ(recovered.ledger.balance(recovered.actors.accountFor(recovered.buyer).id), Money(12));
    RecordedDecisionPolicy replay(recovered.ledger.decisionTraces());

    MarketRun repeated;
    repeated.start(1);
    const auto rerun = repeated.driver.search(repeated.buyer, "food", repeated.openFood(), orderChoices, replay);
    repeated.finish();
    EXPECT_EQ(replay.remaining(), 0u);
    EXPECT_EQ(rerun.intent.id, outcome.intent.id);
    EXPECT_EQ(rerun.intent.spent, outcome.intent.spent);
    EXPECT_EQ(repeated.ledger.trades().size(), 2u);
    const auto replayed = repeated.ledger.decisionTraces();
    ASSERT_EQ(replayed.size(), traces.size());
    for (std::size_t index = 0; index < traces.size(); ++index) {
        EXPECT_EQ(replayed[index].input_hash, traces[index].input_hash);
        EXPECT_EQ(replayed[index].command, traces[index].command);
        EXPECT_EQ(replayed[index].outcome, traces[index].outcome);
    }
}

TEST(DecisionDriverTest, SearchLimitAndInvalidSelectionHaveDistinctEffects) {
    MarketRun limited;
    limited.start(1);
    const Pick choose([](const DecisionRequest&) { return "buy"; });
    const auto result = limited.driver.search(limited.buyer, "food", limited.openFood(), orderChoices, choose, 1);
    EXPECT_EQ(result.stop, SearchStop::SearchLimit);
    EXPECT_EQ(result.intent.remainingNeed(), Quantity(3));
    EXPECT_EQ(result.intent.spent, Money(0));
    EXPECT_EQ(limited.ledger.decisionTraces(false).back().outcome, "SEARCH_LIMIT");
    ObservationParameters again;
    again.purpose = "food";
    again.existing_intent = result.intent.id;
    again.life_capacity = Quantity(8);
    again.constraints.max_quantity = Quantity(3);
    again.constraints.max_amount = Money(12);
    again.constraints.channels = {TradeChannel::Retail};
    const auto repeated = limited.driver.search(limited.buyer, "next-slot", again, orderChoices, choose);
    EXPECT_EQ(repeated.stop, SearchStop::SearchLimit);
    EXPECT_TRUE(repeated.attempts.empty());
    ASSERT_EQ(limited.ledger.orderHistory().size(), 1u);


    MarketRun invalid;
    invalid.start(1);
    const auto params = invalid.openFood();
    const auto version = invalid.ledger.stateVersion();
    const auto commands = invalid.command;
    const Pick broken([](const DecisionRequest&) { return "absent"; });
    EXPECT_THROW(invalid.driver.search(invalid.buyer, "food", params, orderChoices, broken), std::invalid_argument);
    EXPECT_EQ(invalid.ledger.stateVersion(), version);
    EXPECT_EQ(invalid.command, commands);
    EXPECT_TRUE(invalid.ledger.decisionTraces(false).empty());
    EXPECT_TRUE(invalid.ledger.trades().empty());
    EXPECT_TRUE(invalid.driver.stopped());
}

TEST(DecisionDriverTest, DistinguishesAffordabilityFromARealPolicyPass) {
    MarketRun unaffordable;
    unaffordable.start(1);
    auto input = unaffordable.openFood();
    input.constraints.max_amount = Money(0);
    const Pick must_not_run([](const DecisionRequest&) {
        ADD_FAILURE() << "policy queried without an affordable quote";
        return "pass";
    });
    EXPECT_EQ(unaffordable.driver.search(unaffordable.buyer, "food", input, orderChoices, must_not_run).stop,
              SearchStop::BudgetExhausted);

    MarketRun passed;
    passed.start(1);
    const Pick skip([](const DecisionRequest&) { return "pass"; });
    const auto choices = [](const Observation& observation) {
        auto options = orderChoices(observation);
        options[0].action = PassAction{"offers-exhausted"};
        return options;
    };
    EXPECT_EQ(passed.driver.search(passed.buyer, "food", passed.openFood(), choices, skip).stop, SearchStop::PolicyPass);
}

TEST(DecisionDriverTest, EarlierUnknownQuoteMustNotPoisonValidSearch) {
    MarketRun run;
    run.start(1);
    const auto input = run.openFood();
    const auto intent = run.ledger.intent(*input.existing_intent);
    const auto rejected = run.ledger.execute(PurchaseOrderCommand{run.id(), std::string(64, 'a'),
        run.ledger.stateVersion(), run.next(8), run.buyer, run.buyer, QuoteId(300), 1, Quantity(1),
        Money(4), false, intent.id, intent.revision});
    ASSERT_EQ(rejected.status, SettlementStatus::Rejected);
    ASSERT_EQ(rejected.reason, SettlementReason::InvalidReference);
    ASSERT_EQ(run.ledger.orderHistory().size(), 1u);
    const Pick choose([](const DecisionRequest&) { return "buy"; });
    const auto outcome = run.driver.search(run.buyer, "after-bad-quote", input, orderChoices, choose);
    EXPECT_EQ(outcome.stop, SearchStop::Filled);
}

TEST(DecisionDriverTest, AmbiguousSettlementStopsBeforeAnotherStoreOrDay) {
    TempJournal journal;
    MarketRun run;
    bool fault = false;
    run.ledger.startJournal(std::make_shared<SettlementJournal>(journal.path, [&](JournalStage stage) {
        if (fault && stage == JournalStage::BeforeStatePublish) throw std::runtime_error("durability boundary");
    }), "driver");
    run.start(1);
    auto input = run.openFood();
    const auto offers = [&](const Observation& observation) {
        auto available = observation;
        available.quotes.erase(std::remove_if(available.quotes.begin(), available.quotes.end(),
            [](const ObservedQuote& row) { return !row.available.value(); }), available.quotes.end());
        return orderChoices(available);
    };
    const Pick choose([&](const DecisionRequest&) { fault = true; return "buy"; });
    EXPECT_THROW(run.driver.search(run.buyer, "food", input, offers, choose), DecisionOutcomeUnknown);
    EXPECT_TRUE(run.driver.stopped());
    EXPECT_TRUE(run.ledger.trades().empty());
    EXPECT_TRUE(run.ledger.decisionTraces().empty());
    ASSERT_EQ(run.ledger.decisionTraces(false).size(), 1u);
    EXPECT_THROW(run.driver.enterPhase(9, {run.buyer}), std::logic_error);

    MarketRun recovered;
    JournalReader reader(journal.path);
    const auto recovery = recovered.ledger.recoverJournal(reader, "driver");
    EXPECT_EQ(recovery.incomplete_day, 1u);
    EXPECT_EQ(recovery.last_committed_day, 0u);
    EXPECT_TRUE(recovered.ledger.decisionTraces().empty());
    EXPECT_EQ(recovered.ledger.trades().size(), 1u);
    EXPECT_EQ(recovered.ledger.intent(*input.existing_intent).fulfilled, Quantity(1));
    EXPECT_TRUE(recovered.ledger.hasUnresolvedDecision());
    EXPECT_THROW(recovered.driver.beginDay(1), std::logic_error);
}

TEST(DecisionDriverTest, RefreshesExactlyOnceAfterARealLedgerVersionChange) {
    MarketRun run;
    run.start(1);
    const auto first = run.openFood();
    std::vector<std::uint64_t> versions;
    std::vector<std::string> ids;
    const Pick changes_once([&](const DecisionRequest& request) {
        versions.push_back(request.stateVersion());
        ids.push_back(request.decisionId());
        if (versions.size() == 1) {
            const auto changed = run.ledger.execute(FoodIntentCommand{run.id(), std::string(64, 'c'),
                run.ledger.stateVersion(), run.next(8), run.owner, run.owner, Quantity(1), Money(0), Quantity(1)});
            EXPECT_EQ(changed.status, SettlementStatus::Succeeded);
        }
        return "pass";
    });
    const auto res = run.driver.search(run.buyer, "food", first, orderChoices, changes_once);
    EXPECT_EQ(res.stop, SearchStop::PolicyPass);
    ASSERT_EQ(versions.size(), 2u);
    EXPECT_EQ(versions.back(), versions.front() + 1);
    EXPECT_NE(ids.front(), ids.back());
    EXPECT_EQ(run.ledger.decisionTraces(false).front().decision_id, ids.back());
    EXPECT_TRUE(run.ledger.trades().empty());
}

TEST(DecisionDriverTest, RefreshesAnIntentRevisionWithoutAGlobalVersionChange) {
    MarketRun run;
    run.start(1);
    const auto params = run.openFood();
    const auto before = run.ledger.intent(*params.existing_intent);
    std::vector<std::uint64_t> versions;
    std::vector<std::uint64_t> revisions;
    const Pick change_intent([&](const DecisionRequest& request) {
        versions.push_back(request.stateVersion());
        revisions.push_back(request.details()->observation.objective.intent_version);
        if (versions.size() == 1) {
            const auto quote = run.ledger.findQuote(run.actor("empty"), run.wheat, 1, TradeChannel::Retail);
            const auto result = run.ledger.execute(PurchaseOrderCommand{run.id(), std::string(64, 'a'),
                run.ledger.stateVersion(), run.next(8), run.buyer, run.buyer, quote->id, 1, Quantity(1),
                Money(1), true, before.id, before.revision});
            EXPECT_EQ(result.reason, SettlementReason::InsufficientGoods);
        } else {
            const auto& orders = request.candidates();
            const auto selected = std::find_if(orders.begin(), orders.end(), [](const Candidate& option) {
                return std::holds_alternative<PlaceOrderAction>(option.action);
            });
            if (selected != orders.end()) {
                EXPECT_NE(run.ledger.quote(std::get<PlaceOrderAction>(selected->action).quote_id).seller, run.actor("empty"));
            }
        }
        return "pass";
    });
    EXPECT_EQ(run.driver.search(run.buyer, "food", params, orderChoices, change_intent).stop, SearchStop::PolicyPass);
    ASSERT_EQ(versions.size(), 2u);
    ASSERT_EQ(revisions.size(), 2u);
    EXPECT_EQ(versions.front(), versions.back());
    EXPECT_EQ(revisions.front() + 1, revisions.back());
    EXPECT_FALSE(run.ledger.hasUnresolvedDecision());
}

TEST(DecisionDriverTest, RotatesStableActorOrderAndRejectsIneligiblePhases) {
    MarketRun run;
    run.start(1);
    auto sorted = std::vector<ActorId>{run.buyer, run.owner};
    std::sort(sorted.begin(), sorted.end());
    EXPECT_THROW(run.driver.enterPhase(1, sorted), std::logic_error);
    EXPECT_THROW(run.driver.enterPhase(3, {run.government}), std::invalid_argument);
    EXPECT_EQ(run.driver.enterPhase(3, {run.owner, run.buyer}), sorted);
    EXPECT_THROW(run.driver.enterPhase(3, {run.buyer}), std::invalid_argument);
    EXPECT_THROW(run.driver.enterPhase(10, sorted), std::logic_error);
    run.finish();
    run.start(2);
    std::reverse(sorted.begin(), sorted.end());
    EXPECT_EQ(run.driver.enterPhase(3, {run.owner, run.buyer}), sorted);
}

} // namespace
