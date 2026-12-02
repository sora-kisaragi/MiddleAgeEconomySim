#include "decision/decision_execution.h"
#include "decision/household_food.h"

#include <gtest/gtest.h>

using namespace economy;

namespace {

Personality tastes(std::uint16_t bread, std::uint16_t caution = 0) {
    return Personality({bread, caution, 0, 0, 0, 0, 0});
}

class HouseholdFoodTest : public ::testing::Test {
protected:
    ActorRegistry actors = ActorRegistry::fromSpecs({
        {"buyer", "買い手", ActorKind::Person}, {"owner", "店主", ActorKind::Person},
        {"a-store", "商店A", ActorKind::Business, "owner", true},
        {"b-store", "商店B", ActorKind::Business, "owner", true},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    ActorId buyer = id("buyer"), store_a = id("a-store"), store_b = id("b-store");
    ProductId wheat{1}, bread{2};
    FoodChoiceSettings config{wheat, bread, Quantity(1), Quantity(2), Money(20), 1024};
    std::optional<FoodIntentPreference> preference;
    SettlementService ledger{actors, {{actors.accountFor(buyer).id, Money(40)}}, {}, stocks()};
    Quote cheap_wheat = ledger.publishQuote(store_a, wheat, Money(5), 1, 1, TradeChannel::Retail, actors.storeFor(store_a));
    Quote other_wheat = ledger.publishQuote(store_b, wheat, Money(5), 1, 1, TradeChannel::Retail, actors.storeFor(store_b));
    Quote cheap_bread = ledger.publishQuote(store_a, bread, Money(10), 1, 1, TradeChannel::Retail, actors.storeFor(store_a));

    ActorId id(const std::string& key) const { return actors.actorByKey(key).id; }
    GoodsSetup stocks() const {
        GoodsSetup setup;
        setup.products = {wheat, bread};
        setup.food_units = {{wheat, Quantity(1)}, {bread, Quantity(2)}};
        setup.balances = {{{store_a, wheat}, Quantity(2)}, {{store_b, wheat}, Quantity(4)},
                          {{store_a, bread}, Quantity(2)}};
        return setup;
    }

    ObservationParameters parameters(Quantity need, Money cap) const {
        ObservationParameters input;
        input.purpose = "food";
        input.required = need;
        input.budget = cap;
        input.constraints.max_quantity = Quantity(9);
        input.constraints.max_amount = cap;
        input.constraints.channels = {TradeChannel::Retail};
        return input;
    }

    Observation observe(GameTime time, ObservationParameters input) const {
        return buildObservation(actors, ledger, buyer, time, std::move(input));
    }

    DecisionExecution choose(GameTime time, const ObservationParameters& input, CommandId command) {
        const auto request = makeHouseholdFoodRequest(actors, ledger,
            {"run-a", "food-" + std::to_string(time.sequence_in_day), buyer, time, "food",
             {std::string(64, 'a'), "traits.v1", "food.v1", "rule.v1"}, input,
             {}}, config, input.existing_intent ? preference : std::nullopt);
        auto result = DecisionInvocation(request.decision, "run-a").invokeLocal(HouseholdFoodPolicy(), actors, ledger,
            [command] { return command; });
        if (!input.existing_intent && result.receipt.intent) {
            preference = FoodIntentPreference{*result.receipt.intent, request.preference_spend_ceiling};
        }
        return result;
    }
};

TEST_F(HouseholdFoodTest, ReservesAfterFoodAndUsesBreadPreferenceWithinTheBudget) {
    auto observed = observe(GameTime(1, 8, 1), parameters(Quantity(3), Money(40)));
    for (auto& quote : observed.quotes) {
        if (quote.quote.product == bread) quote.available = Quantity(1);
    }
    const auto bread_plan = planHouseholdFood(observed, config, tastes(10000, 10000));
    EXPECT_EQ(bread_plan.status, FoodPlanStatus::Complete);
    EXPECT_EQ(bread_plan.budget, Money(20));
    EXPECT_EQ(bread_plan.purchase_credit, Quantity(3));
    const auto at_fifteen = observe(GameTime(1, 8, 1), parameters(Quantity(3), Money(15)));
    const auto example = planHouseholdFood(at_fifteen, config, tastes(10000));
    ASSERT_EQ(example.orders.size(), 2u);
    EXPECT_EQ(example.orders[0].product, bread);
    EXPECT_EQ(example.orders[0].quantity, Quantity(1));
    EXPECT_EQ(example.orders[1].product, wheat);
    EXPECT_EQ(example.orders[1].quantity, Quantity(1));
    EXPECT_EQ(example.cost, Money(15));
    const auto unguarded = planHouseholdFood(observed, config, tastes(10000, 0));
    EXPECT_EQ(unguarded.budget, Money(40));

    for (auto& quote : observed.quotes) {
        if (quote.quote.product == bread) quote.quote.unit_price = Money(13);
    }
    const auto wheat_plan = planHouseholdFood(observed, config, tastes(0, 10000));
    EXPECT_EQ(wheat_plan.cost, Money(15));
    ASSERT_EQ(wheat_plan.orders.size(), 2u);
    EXPECT_EQ(wheat_plan.orders.front().quote, cheap_wheat.id);
    EXPECT_EQ(wheat_plan.orders.back().quote, other_wheat.id);
    EXPECT_EQ(planHouseholdFood(observed, config, tastes(10000, 10000)).cost, Money(18));
}

TEST_F(HouseholdFoodTest, RealSettlementResearchKeepsTheOriginalBudgetAndDemand) {
    auto input = parameters(Quantity(3), Money(15));
    const auto initial = choose(GameTime(1, 8, 1), input, CommandId(1));
    ASSERT_EQ(initial.receipt.status, ReceiptStatus::Applied);
    ASSERT_TRUE(initial.settlement->intent_id);
    EXPECT_THROW(choose(GameTime(1, 8, 2), input, CommandId(2)), std::invalid_argument);
    input.existing_intent = initial.settlement->intent_id;
    const auto first = choose(GameTime(1, 8, 2), input, CommandId(2));
    ASSERT_EQ(first.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(buyer, bread), Quantity(1));
    EXPECT_EQ(ledger.intent(*input.existing_intent).remainingNeed(), Quantity(1));

    const auto clear = ledger.execute(GoodsFlowCommand{CommandId(3), std::string(64, 'e'), ledger.stateVersion(),
        GameTime(1, 8, 3), store_a, id("owner"), GoodsFlowKind::Disposal, wheat, Quantity(2), {}});
    ASSERT_EQ(clear.status, SettlementStatus::Succeeded);
    const auto search = choose(GameTime(1, 8, 4), input, CommandId(4));
    ASSERT_EQ(search.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(std::get<PlaceOrderAction>(search.selected.action).quote_id, other_wheat.id);
    EXPECT_EQ(ledger.goodsBalance(buyer, wheat), Quantity(1));
    const auto closed = ledger.intent(*input.existing_intent);
    EXPECT_EQ(closed.remainingNeed(), Quantity(0));
    EXPECT_EQ(closed.required_purchase, Quantity(3));
    EXPECT_EQ(closed.spent, Money(15));
    EXPECT_EQ(ledger.foodDemand(closed.id), Quantity(3));
    EXPECT_EQ(choose(GameTime(1, 8, 5), input, CommandId(5)).receipt.status, ReceiptStatus::Passed);
    EXPECT_FALSE(ledger.result(CommandId(5)));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST_F(HouseholdFoodTest, HeldFoodAndWholeBreadKeepPurchaseCreditBounded) {
    const auto remove_wheat = [&](ActorId seller, std::int64_t amount, unsigned sequence) {
        return ledger.execute(GoodsFlowCommand{CommandId(sequence), std::string(64, 'e'), ledger.stateVersion(),
            GameTime(1, 8, sequence), seller, id("owner"), GoodsFlowKind::Disposal, wheat, Quantity(amount), {}});
    };
    ASSERT_EQ(remove_wheat(store_a, 2, 1).status, SettlementStatus::Succeeded);
    ASSERT_EQ(remove_wheat(store_b, 4, 2).status, SettlementStatus::Succeeded);
    auto input = parameters(Quantity(1), Money(10));
    const auto initial = choose(GameTime(1, 8, 3), input, CommandId(3));
    ASSERT_EQ(initial.receipt.status, ReceiptStatus::Applied);
    input.existing_intent = initial.settlement->intent_id;
    const auto whole_bread = choose(GameTime(1, 8, 4), input, CommandId(4));
    ASSERT_EQ(whole_bread.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(buyer, bread), Quantity(1));
    EXPECT_EQ(ledger.intent(*input.existing_intent).fulfilled, Quantity(1));

    input.existing_intent.reset();
    const auto observed = observe(GameTime(2, 8, 1), input);
    const auto held = planHouseholdFood(observed, config, tastes(0));
    EXPECT_EQ(held.secured_credit, Quantity(1));
    EXPECT_EQ(held.status, FoodPlanStatus::Satisfied);
    EXPECT_EQ(householdFoodCandidates(observed, held).size(), 1u);
}

TEST_F(HouseholdFoodTest, DistinguishesNoStockNoFundsAndSearchBound) {
    auto observed = observe(GameTime(1, 8, 1), parameters(Quantity(3), Money(0)));
    EXPECT_EQ(planHouseholdFood(observed, config, tastes(10000)).status, FoodPlanStatus::InsufficientFunds);
    observed.quotes.clear();
    EXPECT_EQ(planHouseholdFood(observed, config, tastes(0)).status, FoodPlanStatus::InsufficientStock);
    observed = observe(GameTime(1, 8, 1), parameters(Quantity(3), Money(15)));
    config.plan_search_limit = 1;
    EXPECT_EQ(planHouseholdFood(observed, config, tastes(0)).status, FoodPlanStatus::SearchLimit);
}

TEST_F(HouseholdFoodTest, ReplanningCannotRenewThePreferenceAllowance) {
    auto input = parameters(Quantity(4), Money(32));
    auto observed = observe(GameTime(1, 8, 1), input);
    for (auto& quote : observed.quotes) {
        if (quote.quote.product == bread) quote.quote.unit_price = Money(12);
    }
    const auto initial = planHouseholdFood(observed, config, tastes(2500));
    EXPECT_EQ(initial.budget, Money(32));
    EXPECT_EQ(initial.preference_spend_ceiling, Money(23));
    ASSERT_EQ(initial.orders.front().product, bread);
    EXPECT_EQ(initial.orders.front().quantity, Quantity(1));
    EXPECT_EQ(initial.cost, Money(22));

    observed.objective.intent = IntentId(1);
    observed.objective.secured = Quantity(2);
    observed.objective.remaining = Quantity(2);
    observed.objective.remaining_units = Quantity(8);
    observed.objective.spent = Money(12);
    observed.self.cash = Money(28);
    EXPECT_THROW(planHouseholdFood(observed, config, tastes(2500)), std::invalid_argument);
    const FoodIntentPreference cap{IntentId(1), initial.preference_spend_ceiling};
    const auto retry = planHouseholdFood(observed, config, tastes(2500), cap);
    EXPECT_EQ(retry.cost, Money(10));
    ASSERT_EQ(retry.orders.front().product, wheat);
    EXPECT_EQ(retry.preference_spend_ceiling, Money(23));

    // Actual supply changes may make the necessary food more expensive.
    for (auto& quote : observed.quotes) {
        if (quote.quote.product == wheat) quote.available = Quantity(0);
    }
    const auto fallback = planHouseholdFood(observed, config, tastes(2500), cap);
    EXPECT_EQ(fallback.cost, Money(12));
    EXPECT_EQ(fallback.purchase_credit, Quantity(2));
}

} // namespace
