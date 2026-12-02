#include "decision/decision_driver.h"
#include "decision/mock_model_policy.h"

#include <chrono>
#include <gtest/gtest.h>

using namespace economy;
using namespace std::chrono_literals;

namespace {

class Rule final : public IDecisionPolicy {
public:
    DecisionResponse decide(const DecisionRequest& request) const override {
        ++calls;
        return {"decision.v1", request.decisionId(), request.inputHash(), request.candidates().back().id,
            ReasonCode::FoodPriority};
    }
    mutable int calls = 0;
};

struct TestJournal {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("mock-model-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    ~TestJournal() { std::error_code error; std::filesystem::remove(path, error); }
};

std::string modelBody(const std::string& request, std::string candidate, bool wrong_id = false) {
    const auto field = [&](const std::string& name) {
        const auto marker = "\"" + name + "\":\"";
        const auto start = request.find(marker);
        if (start == std::string::npos) throw std::logic_error("missing model request field");
        const auto first = start + marker.size();
        const auto last = request.find('"', first);
        if (last == std::string::npos) throw std::logic_error("unterminated model request field");
        return request.substr(first, last - first);
    };
    return "{\"schema_version\":\"decision.v1\",\"decision_id\":\"" +
        (wrong_id ? std::string("other") : field("decision_id")) +
        "\",\"input_hash\":\"" + field("input_hash") + "\",\"candidate_id\":\"" +
        candidate + "\",\"reason_code\":\"FOOD_PRIORITY\"}";
}

class ShopFixture {
public:
    explicit ShopFixture(std::string run = "mock-run")
        : driver(actors, ledger, {std::move(run), {std::string(64, 'a'), "traits.v1", "food.v1", "mock.v1"}},
            [&](std::uint64_t day, unsigned phase) { return GameTime(day, phase, ++clock); },
            [&] { return CommandId(++commands); }) {}

    const ActorRegistry actors = ActorRegistry::fromSpecs({
        {"buyer", "Buyer", ActorKind::Person}, {"seller", "Owner", ActorKind::Person},
        {"shop", "Store", ActorKind::Business, "seller", true},
        {"gov", "Government", ActorKind::Government}, {"lender", "Lender", ActorKind::Lender}});
    const ActorId buyer = actors.actorByKey("buyer").id, shop = actors.actorByKey("shop").id;
    const ProductId wheat{1};
    SettlementService ledger{actors, {{actors.accountFor(buyer).id, Money(10)}}, {}, goods()};
    std::uint64_t clock = 0, commands = 0;
    DecisionDriver driver;

    GoodsSetup goods() const {
        GoodsSetup value;
        value.products.insert(wheat);
        value.food_units.emplace(wheat, Quantity(1));
        value.balances.emplace(std::make_pair(shop, wheat), Quantity(2));
        return value;
    }

    ObservationParameters begin() {
        ledger.beginDay(1);
        driver.beginDay(1);
        const auto result = ledger.execute(LaborDayCommand{CommandId(++commands), std::string(64, 'a'),
            ledger.stateVersion(), GameTime(1, 1, ++clock), actors.institution(ActorKind::Government),
            {}, LaborDayAction::Advance, {}});
        if (result.status != SettlementStatus::Succeeded) throw std::logic_error("test daily setup failed");
        ledger.publishQuote(shop, wheat, Money(4), 1, 1, TradeChannel::Retail, actors.storeFor(shop));
        const auto opened = ledger.execute(FoodIntentCommand{CommandId(++commands), std::string(64, 'a'),
            ledger.stateVersion(), GameTime(1, 8, ++clock), buyer, buyer, Quantity(1), Money(5), Quantity(1)});
        if (!opened.intent_id) throw std::logic_error("test intent did not open");
        ObservationParameters params;
        params.purpose = "food";
        params.existing_intent = opened.intent_id;
        params.life_capacity = Quantity(8);
        params.constraints.max_amount = Money(5);
        params.constraints.max_quantity = Quantity(1);
        params.constraints.channels = {TradeChannel::Retail};
        driver.enterPhase(8, {buyer});
        return params;
    }

    void commit() {
        const auto result = ledger.execute(LaborDayCommand{CommandId(++commands), std::string(64, 'a'),
            ledger.stateVersion(), GameTime(1, 12, ++clock), actors.institution(ActorKind::Government),
            {}, LaborDayAction::Close, {}});
        ASSERT_EQ(result.status, SettlementStatus::Succeeded);
        ledger.commitDay(1);
    }

    PurchaseSearchResult buy(ObservationParameters params, const IDecisionPolicy& policy) {
        return driver.search(buyer, "food", std::move(params), [&](const Observation& observation) {
            return std::vector<Candidate>{{"pass", PassAction{"skip"}},
                {"buy", PlaceOrderAction{*observation.objective.intent, observation.quotes.front().quote.id,
                    Quantity(1), Money(4), false}}};
        }, policy);
    }
};

TEST(MockModelPolicyTest, RejectedAndLateRepliesUseOneFallbackThroughRealSettlement) {
    enum class Fault { Missing, TimeLimit, InvalidJson, BadId, BadCandidate, WrongRun, Late };
    const std::vector<std::pair<Fault, ModelOutcome>> cases{
        {Fault::Missing, ModelOutcome::Unavailable}, {Fault::TimeLimit, ModelOutcome::TimedOut},
        {Fault::InvalidJson, ModelOutcome::InvalidJson}, {Fault::BadId, ModelOutcome::InvalidSelection},
        {Fault::BadCandidate, ModelOutcome::InvalidSelection}, {Fault::WrongRun, ModelOutcome::InvalidSelection},
        {Fault::Late, ModelOutcome::Late}};
    for (const auto& [fault, expected] : cases) {
        ShopFixture world;
        Rule fallback;
        int asked = 0;
        MockModelPolicy model([&](const std::string& run, const std::string& json, std::chrono::milliseconds deadline) {
            ++asked;
            EXPECT_EQ(deadline, 10ms);
            if (fault == Fault::Missing) return SimulatedReply{SimulatedReplyStatus::Unavailable, run, 0ms, {}};
            if (fault == Fault::TimeLimit) return SimulatedReply{SimulatedReplyStatus::TimedOut, run, deadline, {}};
            if (fault == Fault::InvalidJson) return SimulatedReply{SimulatedReplyStatus::Responded, run, 1ms, "{"};
            return SimulatedReply{SimulatedReplyStatus::Responded,
                fault == Fault::WrongRun ? "old-run" : run, fault == Fault::Late ? deadline : 1ms,
                modelBody(json, fault == Fault::BadCandidate ? "invented" : "buy", fault == Fault::BadId)};
        }, fallback, 10ms);
        EXPECT_EQ(world.buy(world.begin(), model).stop, SearchStop::Filled);
        EXPECT_EQ(asked, 1);
        EXPECT_EQ(fallback.calls, 1);
        ASSERT_EQ(model.archive().size(), 1u);
        EXPECT_EQ(model.archive().front().outcome, expected);
        ASSERT_EQ(world.ledger.trades().size(), 1u);
        EXPECT_EQ(world.ledger.trades().front().amount, Money(4));
        EXPECT_EQ(world.ledger.balance(world.actors.accountFor(world.buyer).id), Money(6));
    }
}

TEST(MockModelPolicyTest, AClosedDeadlineCachesTheFallbackAndIgnoresLaterReplies) {
    ShopFixture fixture;
    const auto params = fixture.begin();
    const auto quote = fixture.ledger.publicQuotes(1).front();
    const auto request = makeDecisionRequest(fixture.actors, fixture.ledger,
        {"mock-run", "late-1", fixture.buyer, GameTime(1, 8, 5), "food",
            {std::string(64, 'a'), "traits.v1", "food.v1", "mock.v1"}, params,
            {{"pass", PassAction{"skip"}},
             {"buy", PlaceOrderAction{*params.existing_intent, quote.id, Quantity(1), Money(4), false}}}});
    Rule fallback;
    int calls = 0;
    MockModelPolicy model([&](const std::string& run, const std::string& json, auto duration) {
        ++calls;
        return SimulatedReply{SimulatedReplyStatus::Responded, run,
            calls == 1 ? duration : 0ms, modelBody(json, "pass")};
    }, fallback, 10ms);
    EXPECT_EQ(model.decide(request).candidate_id, "buy");
    EXPECT_EQ(model.decide(request).candidate_id, "buy");
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(fallback.calls, 1);
    ASSERT_EQ(model.archive().size(), 1u);
    EXPECT_EQ(model.archive().front().outcome, ModelOutcome::Late);
    EXPECT_TRUE(fixture.ledger.trades().empty());
}

TEST(MockModelPolicyTest, ArchivedChoiceVerifiesBothHashesAcrossRuns) {
    ShopFixture first;
    Rule fallback;
    MockModelPolicy model([](const std::string& run, const std::string& request, auto) {
        return SimulatedReply{SimulatedReplyStatus::Responded, run, 1ms, modelBody(request, "buy")};
    }, fallback, 10ms);
    EXPECT_EQ(first.buy(first.begin(), model).stop, SearchStop::Filled);
    first.commit();
    EXPECT_EQ(fallback.calls, 0);
    auto archived = decodeModelChoices(encodeModelChoices(model.archive()));
    ASSERT_EQ(archived.size(), 1u);
    EXPECT_EQ(archived.front().outcome, ModelOutcome::Accepted);
    EXPECT_NE(archived.front().input_hash, archived.front().candidate_hash);
    ReplayModelChoices saved(archived);
    ShopFixture next("another-run");
    EXPECT_EQ(next.buy(next.begin(), saved).stop, SearchStop::Filled);
    next.commit();
    EXPECT_EQ(saved.remaining(), 0u);
    ASSERT_EQ(next.ledger.trades().size(), 1u);
    EXPECT_EQ(next.ledger.trades().front().amount, first.ledger.trades().front().amount);
    EXPECT_EQ(next.ledger.decisionTraces().front().input_hash, first.ledger.decisionTraces().front().input_hash);

    for (bool change_candidate : {false, true}) {
        auto bad = archived;
        (change_candidate ? bad.front().candidate_hash : bad.front().input_hash) = std::string(64, '0');
        ReplayModelChoices tampered(std::move(bad));
        ShopFixture rejected;
        EXPECT_THROW(rejected.buy(rejected.begin(), tampered), std::invalid_argument);
        EXPECT_TRUE(rejected.ledger.trades().empty());
        EXPECT_EQ(tampered.remaining(), 1u);
    }
}

TEST(MockModelPolicyTest, UnknownSettlementAfterModelAcceptanceNeverCallsFallback) {
    ShopFixture live;
    TestJournal journal;
    bool fail = false;
    live.ledger.startJournal(std::make_shared<SettlementJournal>(journal.path, [&](JournalStage event) {
        if (fail && event == JournalStage::BeforeStatePublish) throw std::runtime_error("test publication boundary");
    }), "mock-model");
    Rule fallback;
    MockModelPolicy model([&](const std::string& run, const std::string& request, auto) {
        fail = true;
        return SimulatedReply{SimulatedReplyStatus::Responded, run, 1ms, modelBody(request, "buy")};
    }, fallback, 10ms);
    EXPECT_THROW(live.buy(live.begin(), model), DecisionOutcomeUnknown);
    EXPECT_TRUE(live.driver.stopped());
    EXPECT_EQ(fallback.calls, 0);
    ASSERT_EQ(model.archive().size(), 1u);
    EXPECT_EQ(model.archive().front().outcome, ModelOutcome::Accepted);
    EXPECT_TRUE(live.ledger.trades().empty());

    ShopFixture recovered;
    JournalReader reader(journal.path);
    const auto state = recovered.ledger.recoverJournal(reader, "mock-model");
    EXPECT_EQ(state.incomplete_day, 1u);
    ASSERT_EQ(recovered.ledger.trades().size(), 1u);
    EXPECT_THROW(recovered.driver.beginDay(1), std::logic_error);
}

} // namespace
