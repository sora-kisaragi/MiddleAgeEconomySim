#include "decision/decision_execution.h"
#include "decision/decision_response_json.h"

#include <gtest/gtest.h>

using namespace economy;

namespace {

class CanonicalDecisionRequestTest : public ::testing::Test {
protected:
    ActorRegistry actors = ActorRegistry::fromSpecs({
        {"buyer", "買い手", ActorKind::Person}, {"other", "別家計", ActorKind::Person},
        {"farm", "農場", ActorKind::Business, "buyer"},
        {"store", "商店", ActorKind::Business, "other", true},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    ActorId buyer = id("buyer"), other = id("other"), farm = id("farm"), store = id("store"), lender = id("lender");
    ProductId wheat{1};
    SettlementService ledger{actors,
        {{actors.accountFor(buyer).id, Money(100)}, {actors.accountFor(other).id, Money(987654)},
         {actors.accountFor(farm).id, Money(50)}, {actors.accountFor(store).id, Money(20)},
         {actors.accountFor(lender).id, Money(1000)}}, {}, opening()};
    Quote retail = ledger.publishQuote(store, wheat, Money(10), 1, 2, TradeChannel::Retail, actors.storeFor(store));

    ActorId id(const std::string& key) const { return actors.actorByKey(key).id; }
    GoodsSetup opening() const {
        GoodsSetup goods;
        goods.products.insert(wheat);
        goods.food_units.emplace(wheat, Quantity(1));
        goods.balances.emplace(std::make_pair(store, wheat), Quantity(4));
        goods.balances.emplace(std::make_pair(farm, wheat), Quantity(9));
        goods.worker_capacity.emplace(buyer, Quantity(8));
        goods.labor.emplace(farm, Quantity(2));
        return goods;
    }

    DecisionDraft draft(ActorId actor, unsigned phase, std::uint64_t sequence) const {
        ObservationParameters input;
        input.purpose = "food";
        input.required = Quantity(2);
        input.budget = Money(20);
        input.life_capacity = Quantity(8);
        input.constraints.max_quantity = Quantity(4);
        input.constraints.max_amount = Money(20);
        input.constraints.allowed_recipes.insert("grain");
        input.constraints.price_bounds.emplace(wheat, std::make_pair(Money(1), Money(20)));
        input.constraints.channels = {TradeChannel::Retail};
        return {"run-a", "decision-1", actor, GameTime(1, phase, sequence), "daily-slot",
                {std::string(64, 'b'), "traits.v1", "candidates.v1", "rule.v1"}, input,
                {{"pass", PassAction{"no action"}}}};
    }

    IntentId openFood(unsigned sequence = 1) {
        const auto result = ledger.execute(FoodIntentCommand{CommandId(sequence), std::string(64, 'a'), ledger.stateVersion(),
            GameTime(1, 8, sequence), buyer, buyer, Quantity(2), Money(20), Quantity(2)});
        if (!result.intent_id) throw std::runtime_error("failed to open test intent");
        return *result.intent_id;
    }

    DecisionDraft shopDraft(IntentId intent) const {
        auto request = draft(buyer, 8, 2);
        request.parameters.existing_intent = intent;
        request.candidates.push_back({"buy", PlaceOrderAction{intent, retail.id, Quantity(1), Money(10), false},
                                     {{"fulfillment", SignedInteger(1)}, {"coverage", IntegerRatio{SignedInteger(1), Quantity(2)}}}});
        return request;
    }
};

DecisionResponse answer(const DecisionRequest& request, std::string id) {
    return {"decision.v1", request.decisionId(), request.inputHash(), std::move(id), ReasonCode::FoodPriority};
}

class Select final : public IDecisionPolicy {
public:
    explicit Select(std::string id) : selected_(std::move(id)) {}
    DecisionResponse decide(const DecisionRequest& request) const override {
        ++calls;
        return answer(request, selected_);
    }
    mutable int calls = 0;

private:
    std::string selected_;
};

TEST_F(CanonicalDecisionRequestTest, UsesOnlyCommittedHistoryAndPhaseTwelveSettledTrades) {
    ledger.beginDay(1);
    ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(1), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 1, 1), id("government"), {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
    const auto intent = openFood(2);
    auto first = draft(buyer, 8, 3);
    first.parameters.existing_intent = intent;
    first.candidates.push_back({"buy", PlaceOrderAction{intent, retail.id, Quantity(1), Money(10), false}});
    const auto request = makeDecisionRequest(actors, ledger, first);
    const auto applied = DecisionInvocation(request, "run-a").receive(actors, ledger, "run-a", answer(request, "buy"),
                                                                       [] { return CommandId(3); });
    ASSERT_EQ(applied.receipt.status, ReceiptStatus::Applied);
    auto midday = draft(buyer, 9, 4);
    EXPECT_EQ(makeDecisionRequest(actors, ledger, midday).details()->observation.history.observations, 0u);
    auto tomorrow = draft(buyer, 12, 5);
    const auto end_request = makeDecisionRequest(actors, ledger, tomorrow);
    EXPECT_EQ(end_request.details()->observation.history.observations, 1u);
    EXPECT_EQ(end_request.details()->observation.history.spending, Money(10));
    const auto day2 = [&] {
        auto d = draft(buyer, 8, 1);
        return DecisionDraft{d.run_id, "day-2", d.actor, GameTime(2, 8, 1), d.slot, d.versions, d.parameters, d.candidates};
    }();
    EXPECT_THROW(makeDecisionRequest(actors, ledger, day2), std::invalid_argument);
    ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(4), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 12, 6), id("government"), {}, LaborDayAction::Close, {}}).status, SettlementStatus::Succeeded);
    ledger.commitDay(1);
    const auto day2_request = makeDecisionRequest(actors, ledger, day2);
    EXPECT_EQ(day2_request.details()->observation.history.start_day, 1u);
    EXPECT_EQ(day2_request.details()->observation.history.end_day, 1u);
    EXPECT_EQ(day2_request.details()->observation.history.spending, Money(10));
}

TEST_F(CanonicalDecisionRequestTest, PreservesPartialFillAndRejectsOutOfScopeOrders) {
    const auto created = ledger.execute(FoodIntentCommand{CommandId(1), std::string(64, 'a'), ledger.stateVersion(),
        GameTime(1, 8, 1), buyer, buyer, Quantity(5), Money(50), Quantity(9)});
    ASSERT_TRUE(created.intent_id);
    auto input = draft(buyer, 8, 2);
    input.parameters.existing_intent = created.intent_id;
    input.parameters.constraints.max_amount = Money(50);
    input.parameters.constraints.max_quantity = Quantity(9);
    input.candidates.push_back({"buy", PlaceOrderAction{*created.intent_id, retail.id, Quantity(5), Money(50), true}});
    auto prohibited = input;
    prohibited.parameters.constraints.channels.clear();
    EXPECT_THROW(makeDecisionRequest(actors, ledger, prohibited), std::invalid_argument);
    auto excessive = input;
    excessive.candidates.back().action = PlaceOrderAction{*created.intent_id, retail.id, Quantity(6), Money(50), true};
    EXPECT_THROW(makeDecisionRequest(actors, ledger, excessive), std::invalid_argument);

    const auto request = makeDecisionRequest(actors, ledger, input);
    const auto result = DecisionInvocation(request, "run-a").receive(actors, ledger, "run-a", answer(request, "buy"),
                                                                      [] { return CommandId(2); });
    EXPECT_EQ(result.receipt.status, ReceiptStatus::Partial);
    EXPECT_EQ(result.receipt.filled_quantity, Quantity(4));
    EXPECT_EQ(result.receipt.remaining_quantity, Quantity(1));
    EXPECT_EQ(result.receipt.spent_amount, Money(40));
    EXPECT_EQ(result.receipt.remaining_budget, Money(10));
    auto next = draft(buyer, 8, 3);
    next.previous_result = result.receipt;
    const auto json = serializeDecisionRequest(makeDecisionRequest(actors, ledger, next));
    EXPECT_NE(json.find("\"status\":\"PARTIAL\""), std::string::npos);
    EXPECT_NE(json.find("\"remaining_budget\":\"10\""), std::string::npos);
    EXPECT_NE(json.find("\"filled_quantity\":\"4\""), std::string::npos);
}

} // namespace

TEST_F(CanonicalDecisionRequestTest, CanonicalBytesAreImmutableAndExcludeTransportRun) {
    const auto intent = openFood();
    ledger.publishQuote(farm, wheat, Money(1), 1, 1, TradeChannel::Wholesale);
    auto source = shopDraft(intent);
    const auto request = makeDecisionRequest(actors, ledger, source);
    source.run_id = "run-b";
    const auto other_run = makeDecisionRequest(actors, ledger, source);
    EXPECT_EQ(request.inputHash(), other_run.inputHash());
    EXPECT_NE(serializeDecisionRequest(request), serializeDecisionRequest(other_run));

    source.versions.config = std::string(64, 'c');
    EXPECT_NE(request.inputHash(), makeDecisionRequest(actors, ledger, source).inputHash());
    source.candidates[1].action = PassAction{"mutated source"};
    const auto bytes = serializeDecisionRequest(request);
    EXPECT_EQ(bytes.rfind("{\"actor_id\":", 0), 0U);
    EXPECT_NE(bytes.find("\"phase\":8"), std::string::npos);
    EXPECT_NE(bytes.find("\"state\":\"1\""), std::string::npos);
    EXPECT_NE(bytes.find("\"cash\":\"100\""), std::string::npos);
    EXPECT_NE(bytes.find("\"kind\":\"PLACE_ORDER\""), std::string::npos);
    EXPECT_EQ(bytes.find("987654"), std::string::npos);
    EXPECT_EQ(bytes.find("mutated source"), std::string::npos);
    EXPECT_EQ(request.details()->observation.quotes.size(), 1U); // no producer offer to the household
    EXPECT_EQ(request.details()->observation.objective.remaining, Quantity(2));
    EXPECT_EQ(request.controllerPersonId(), buyer);
    EXPECT_EQ(ledger.processedCount(), 1U);
}

TEST_F(CanonicalDecisionRequestTest, ValidatedResponseExecutesTheStoredOrderThroughSharedSettlement) {
    const auto intent = openFood();
    const auto request = makeDecisionRequest(actors, ledger, shopDraft(intent));
    DecisionInvocation invocation(request, "run-a");
    int allocated = 0;
    const auto allocator = [&] { ++allocated; return CommandId(2); };
    auto response = answer(request, "buy");
    EXPECT_THROW(invocation.receive(actors, ledger, "run-b", response, allocator), std::invalid_argument);
    response.candidate_id = "not-in-request";
    EXPECT_THROW(invocation.receive(actors, ledger, "run-a", response, allocator), std::invalid_argument);
    response = answer(request, "buy");
    response.schema_version = "decision.v2";
    EXPECT_THROW(invocation.receive(actors, ledger, "run-a", response, allocator), std::invalid_argument);
    response = answer(request, "buy");
    response.decision_id = "other-decision";
    EXPECT_THROW(invocation.receive(actors, ledger, "run-a", response, allocator), std::invalid_argument);
    response = answer(request, "buy");
    response.input_hash = std::string(64, 'c');
    EXPECT_THROW(invocation.receive(actors, ledger, "run-a", response, allocator), std::invalid_argument);
    EXPECT_EQ(allocated, 0);
    const Select policy("buy");
    const auto result = invocation.invokeLocal(policy, actors, ledger, allocator);
    ASSERT_TRUE(result.settlement);
    EXPECT_EQ(result.settlement->status, SettlementStatus::Succeeded);
    EXPECT_EQ(result.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(result.receipt.command, CommandId(2));
    EXPECT_EQ(allocated, 1);
    EXPECT_EQ(policy.calls, 1);
    EXPECT_EQ(ledger.balance(actors.accountFor(buyer).id), Money(90));
    EXPECT_EQ(ledger.goodsBalance(buyer, wheat), Quantity(1));
    EXPECT_EQ(ledger.goodsBalance(store, wheat), Quantity(3));
    EXPECT_THROW(invocation.invokeLocal(policy, actors, ledger, allocator), std::invalid_argument);
    EXPECT_EQ(policy.calls, 1);
    EXPECT_EQ(allocated, 1);

    auto meal = draft(buyer, 9, 3);
    meal.candidates.push_back({"eat", ConsumeAction{{{wheat, Quantity(1)}}}});
    const auto eat = makeDecisionRequest(actors, ledger, meal);
    const auto e = DecisionInvocation(eat, "run-a").receive(actors, ledger, "run-a", answer(eat, "eat"),
                                                          [] { return CommandId(3); });
    EXPECT_EQ(e.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(buyer, wheat), Quantity(0));

    auto dividend = draft(store, 11, 4);
    dividend.candidates.push_back({"pay", DistributeAction{other, Money(5), Money(0)}});
    const auto payout = makeDecisionRequest(actors, ledger, dividend);
    const auto p = DecisionInvocation(payout, "run-a").receive(actors, ledger, "run-a", answer(payout, "pay"),
                                                              [] { return CommandId(4); });
    EXPECT_EQ(p.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.balance(actors.accountFor(other).id), Money(987659));
}

TEST_F(CanonicalDecisionRequestTest, BindsToLedgerAndRejectsStaleVersionBeforePolicy) {
    const auto request = makeDecisionRequest(actors, ledger, draft(buyer, 2, 1));
    DecisionInvocation invocation(request, "run-a");
    SettlementService different(actors, {{actors.accountFor(buyer).id, Money(100)}}, {}, opening());
    const Select policy("pass");
    EXPECT_THROW(invocation.invokeLocal(policy, actors, different, {}), std::invalid_argument);
    ASSERT_EQ(ledger.execute(CashTransferCommand{CommandId(1), std::string(64, 'a'), 0,
        GameTime(1, 2, 1), buyer, buyer, actors.accountFor(buyer).id, {{actors.accountFor(other).id, Money(1)}}}).status,
        SettlementStatus::Succeeded);
    EXPECT_THROW(invocation.invokeLocal(policy, actors, ledger, {}), std::invalid_argument);
    EXPECT_EQ(policy.calls, 0);
}

TEST_F(CanonicalDecisionRequestTest, DefinesCanonicalFundingHiringProductionAndDayEndChoices) {
    auto funding = draft(buyer, 2, 1);
    funding.parameters.constraints.eligible_for_loan = true;
    funding.parameters.public_loans.push_back({LoanOfferId(1), lender, Money(50), 500, 1, 1, 3});
    funding.candidates.push_back({"capital", CapitalContributionAction{buyer, farm, Money(5)}});
    funding.candidates.push_back({"loan", RequestLoanAction{LoanOfferId(1), buyer, Money(20), "food"}});
    const auto finance = makeDecisionRequest(actors, ledger, funding);
    EXPECT_NE(serializeDecisionRequest(finance).find("\"kind\":\"CAPITAL_CONTRIBUTION\""), std::string::npos);
    const auto result = DecisionInvocation(finance, "run-a").receive(actors, ledger, "run-a", answer(finance, "loan"),
                                                                    [] { return CommandId(1); });
    ASSERT_TRUE(result.settlement && result.settlement->loan_id);
    EXPECT_EQ(ledger.loan(*result.settlement->loan_id).grace_days, 3);
    EXPECT_EQ(ledger.balance(actors.accountFor(buyer).id), Money(120));

    auto posting = draft(farm, 3, 2);
    posting.candidates.push_back({"posting", PostJobAction{farm, Money(2), Quantity(1), Quantity(2), "farming"}});
    const auto job = makeDecisionRequest(actors, ledger, posting);
    const auto prepared = DecisionInvocation(job, "run-a").receive(actors, ledger, "run-a", answer(job, "posting"), {});
    EXPECT_EQ(prepared.receipt.status, ReceiptStatus::Prepared);
    EXPECT_FALSE(prepared.settlement);

    auto accept = draft(buyer, 3, 2);
    accept.parameters.public_jobs.push_back({JobOfferId(1), farm, Money(2), Quantity(2), "farming", 1, 1});
    accept.candidates.push_back({"accept", AcceptJobAction{JobOfferId(1), buyer, Quantity(2)}});
    const auto job_request = makeDecisionRequest(actors, ledger, accept);
    EXPECT_NE(serializeDecisionRequest(job_request).find("\"kind\":\"ACCEPT_JOB\""), std::string::npos);

    auto primary = draft(farm, 4, 3);
    primary.candidates.push_back({"grow", ProduceAction{"grain", Quantity(1), Quantity(2), {}}});
    const auto production = makeDecisionRequest(actors, ledger, primary);
    EXPECT_NE(serializeDecisionRequest(production).find("\"kind\":\"PRODUCE\""), std::string::npos);

    auto intent = draft(buyer, 8, 4);
    intent.candidates.push_back({"open", SetPurchaseIntentAction{"food", {}, {}, Quantity(2), Money(20)}});
    const auto plan = makeDecisionRequest(actors, ledger, intent);
    const auto opened = DecisionInvocation(plan, "run-a").receive(actors, ledger, "run-a", answer(plan, "open"),
                                                                [] { return CommandId(2); });
    EXPECT_EQ(opened.receipt.status, ReceiptStatus::Applied);
    EXPECT_TRUE(ledger.foodIntent(buyer, 1));

    auto end = draft(farm, 12, 5);
    end.candidates.push_back({"price", SetNextPriceAction{wheat, TradeChannel::Retail, Money(11), 2}});
    end.candidates.push_back({"operate", SetOperatingPlanAction{"grain", Quantity(1), OperatingStatus::Active,
                                                               OperatingReason::Plan}});
    end.previous_result = DecisionReceipt{"previous", "action", ReceiptStatus::Unknown, CommandId(2)};
    const auto tomorrow = makeDecisionRequest(actors, ledger, end);
    const auto bytes = serializeDecisionRequest(tomorrow);
    EXPECT_NE(bytes.find("\"kind\":\"SET_NEXT_PRICE\""), std::string::npos);
    EXPECT_NE(bytes.find("\"kind\":\"SET_OPERATING_PLAN\""), std::string::npos);
    EXPECT_NE(bytes.find("\"status\":\"UNKNOWN\""), std::string::npos);
}

TEST_F(CanonicalDecisionRequestTest, RejectsUnknownOrOutOfScopeCandidatesAndUnboundedInput) {
    const auto intent = openFood();
    const auto reject = [&](const auto& change) {
        auto invalid = shopDraft(intent);
        change(invalid);
        EXPECT_THROW(makeDecisionRequest(actors, ledger, invalid), std::invalid_argument);
    };
    reject([](auto& invalid) {
        std::get<PlaceOrderAction>(invalid.candidates.back().action).quantity = Quantity(3);
    });
    reject([](auto& invalid) { invalid.parameters.existing_intent.reset(); });
    reject([](auto& invalid) { invalid.max_candidates = 1; });
    reject([](auto& invalid) { invalid.max_serialized_bytes = 50; });
    reject([](auto& invalid) {
        invalid.candidates.back().features.emplace("bad_ratio", IntegerRatio{SignedInteger(1), Quantity(0)});
    });
    EXPECT_THROW(parseDecisionResponseJson(
        R"({"schema_version":"decision.v1","decision_id":"d","decision_id":"d","input_hash":"h","candidate_id":"a","reason_code":"NO_ACTION"})"),
        std::invalid_argument);
    EXPECT_EQ(ledger.processedCount(), 1U);
}
