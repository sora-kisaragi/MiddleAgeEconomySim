#include "decision/decision_execution.h"
#include "decision/merchant_policy.h"

#include <gtest/gtest.h>

using namespace economy;

namespace {

const Personality traits(std::uint16_t margin, std::uint16_t inventory, std::uint16_t flex = 0) {
    return Personality({0, 0, 0, 0, margin, inventory, flex});
}

MerchantProductFacts item(ProductId id, std::int64_t stock, std::int64_t today = 120) {
    return {id, Quantity(10), {}, Quantity(stock), Money(stock * 100), {}, Money(100),
        {Money(today), Money(1), Money(300), {}, 0, 0, 1000, 3000}};
}

TEST(MerchantPolicyTest, UsesLatestIntentRevisionsInSevenDaysAndInventoryPreferenceChangesTarget) {
    const ProductId wheat(1);
    const ActorId merchant(7);
    auto facts = item(wheat, 2);
    for (std::uint64_t day = 1; day <= 8; ++day) {
        facts.history.push_back({day, {{IntentId(day), 1, Quantity(day == 1 ? 999 : 1), Quantity(1)}}});
    }
    facts.history.back().outcomes.push_back({IntentId(8), 2, Quantity(3), Quantity(1)});
    facts.history.back().outcomes.push_back({IntentId(8), 2, Quantity(3), Quantity(1)});
    const MerchantPreferenceRanges rules{{1, 3}, {0, 0}, {0, 0}};
    const auto low = planMerchantRestocking(merchant, 9, {facts}, {}, Money(100), Money(0), Money(0), rules, traits(0, 0));
    const auto high = planMerchantRestocking(merchant, 9, {facts}, {}, Money(100), Money(0), Money(0), rules, traits(0, 10000));
    EXPECT_EQ(low.front().demand.days, 7);
    EXPECT_EQ(low.front().demand.units, Quantity(16));
    EXPECT_EQ(low.front().target, Quantity(3));
    EXPECT_EQ(high.front().target, Quantity(7));
    EXPECT_EQ(high.front().shortage, Quantity(5));
}

TEST(MerchantPolicyTest, CostsAndPriceRegulationProduceTheSpecifiedClosingBoundary) {
    const ProductId wheat(1);
    const MerchantPreferenceRanges exact{{1, 1}, {2000, 2000}, {0, 1000}};
    EXPECT_EQ(planMerchantNextPrice(1, item(wheat, 5), exact, traits(0, 0, 10000)).unit_price, Money(125));
    EXPECT_EQ(planMerchantNextPrice(1, item(wheat, 10), exact, traits(0, 0, 10000)).unit_price, Money(120));
    EXPECT_EQ(planMerchantNextPrice(1, item(wheat, 15), exact, traits(0, 0, 10000)).unit_price, Money(115));
    EXPECT_EQ(planMerchantNextPrice(1, item(wheat, 5), exact, traits(0, 0, 0)).unit_price, Money(121));
    auto regulated = item(wheat, 15);
    regulated.price.minimum = Money(118);
    EXPECT_EQ(planMerchantNextPrice(1, regulated, exact, traits(0, 0, 10000)).unit_price, Money(118));
    regulated.price.fixed = Money(200);
    EXPECT_EQ(planMerchantNextPrice(1, regulated, exact, traits(0, 0, 10000)).unit_price, Money(200));
    auto sold_out = item(wheat, 0, 120);
    sold_out.latest_purchase_price = Money(70);
    const MerchantPreferenceRanges responsive{{1, 1}, {0, 0}, {10000, 10000}};
    EXPECT_EQ(planMerchantNextPrice(1, sold_out, responsive, traits(0, 0)).unit_price, Money(77));
    EXPECT_EQ(planMerchantNextPrice(1, sold_out, responsive, traits(0, 0)).effective_day, 2u);
    auto extreme = item(wheat, 1);
    extreme.inventory_book = Money(std::numeric_limits<std::int64_t>::max());
    extreme.initial_forecast = Quantity(1);
    EXPECT_EQ(planMerchantNextPrice(1, extreme, exact, traits(0, 0, 10000)).unit_price, Money(132));
}

TEST(MerchantPolicyTest, AllocatesOneCashBalanceInRelativeShortageOrder) {
    const ProductId wheat(1), bread(2);
    const ActorId merchant(7), producer(8);
    auto grains = item(wheat, 9), baked = item(bread, 1);
    const std::vector<ObservedQuote> offers{
        {{QuoteId(1), producer, wheat, Money(5), 1, 1, TradeChannel::Wholesale, {}}, Quantity(9)},
        {{QuoteId(2), producer, bread, Money(3), 1, 1, TradeChannel::Wholesale, {}}, Quantity(9)}};
    const MerchantPreferenceRanges rules{{1, 1}, {0, 0}, {0, 0}};
    const auto plan = planMerchantRestocking(merchant, 1, {grains, baked}, offers, Money(40), Money(10), Money(5),
                                             rules, traits(0, 0));
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(plan[0].product, bread);
    EXPECT_EQ(plan[0].restock_budget, Money(24));
    EXPECT_EQ(plan[1].product, wheat);
    EXPECT_EQ(plan[1].restock_budget, Money(0));
}

TEST(MerchantPolicyTest, EligibleBudgetSkipsBelowThresholdAndIncludesExactBoundary) {
    const ProductId wheat(1), bread(2);
    const ActorId merchant(7), producer(8);
    const auto grains = item(wheat, 9, 10);
    const auto baked = item(bread, 9, 11);
    const std::vector<ObservedQuote> offers{
        {{QuoteId(1), producer, wheat, Money(10), 1, 1, TradeChannel::Wholesale, {}}, Quantity(1)},
        {{QuoteId(2), producer, bread, Money(10), 1, 1, TradeChannel::Wholesale, {}}, Quantity(1)}};
    const MerchantPreferenceRanges rules{{1, 1}, {1000, 1000}, {0, 0}};
    const auto personality = traits(0, 0);
    const auto prospects = planMerchantRestocking(merchant, 1, {baked, grains}, offers, Money(15), Money(3),
                                                   Money(2), rules, personality);
    const auto eligible = planMerchantRestocking(merchant, 1, {baked, grains}, offers, Money(15), Money(3),
        Money(2), rules, personality, MerchantBudgetOffers::MeetsTargetMargin);
    ASSERT_EQ(prospects.size(), 2U);
    ASSERT_EQ(eligible.size(), 2U);
    EXPECT_EQ(eligible[0].product, wheat);
    EXPECT_EQ(eligible[1].product, bread);
    EXPECT_EQ(prospects[0].restock_budget, Money(10));
    EXPECT_EQ(prospects[1].restock_budget, Money(0));
    EXPECT_EQ(eligible[0].restock_budget, Money(0));
    EXPECT_EQ(eligible[1].restock_budget, Money(10));
}

TEST(MerchantPolicyTest, StandardPolicyPassesLowMarginButItRemainsAValidCommonOrder) {
    const auto registry = ActorRegistry::fromSpecs({
        {"shopper", "商人", ActorKind::Person}, {"owner", "農場主", ActorKind::Person},
        {"shop", "商店", ActorKind::Business, "shopper", true}, {"farm", "農場", ActorKind::Business, "owner"},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    const auto store = registry.actorByKey("shop").id;
    const auto farm = registry.actorByKey("farm").id;
    const ProductId wheat(1);
    GoodsSetup goods;
    goods.products.insert(wheat);
    goods.balances.emplace(std::make_pair(farm, wheat), Quantity(2));
    SettlementService ledger(registry, {{registry.accountFor(store).id, Money(500)}}, {}, goods);
    ledger.publishQuote(farm, wheat, Money(100), 1, 1, TradeChannel::Wholesale);
    const auto retail = ledger.publishQuote(store, wheat, Money(120), 1, 1, TradeChannel::Retail, registry.storeFor(store));
    ObservationParameters parameters;
    parameters.purpose = "restock";
    parameters.target_product = wheat;
    parameters.required = Quantity(2);
    parameters.budget = Money(200);
    parameters.constraints.max_quantity = Quantity(2);
    parameters.constraints.max_amount = Money(200);
    parameters.constraints.channels = {TradeChannel::Wholesale};
    auto facts = item(wheat, 0);
    facts.initial_forecast = Quantity(2);
    const auto observed = buildObservation(registry, ledger, store, GameTime(1, 7, 1), parameters);
    const MerchantPreferenceRanges rules{{1, 1}, {0, 2500}, {1000, 1000}};
    const auto planner = [&](std::uint16_t margin) {
        return planMerchantRestocking(store, 1, {facts}, observed.quotes, Money(500), Money(300), Money(0), rules,
                                      traits(margin, 0)).front();
    };
    const auto makeRequest = [&](GameTime time, const std::string& id, const MerchantProductPlan& plan) {
        const auto observation = buildObservation(registry, ledger, store, time, parameters);
        return makeDecisionRequest(registry, ledger,
            {"run", id, store, time, "merchant",
             {std::string(64, 'a'), "traits.v1", "offers.v1", "merchant.v1"}, parameters,
             merchantPurchaseCandidates(plan, observation, 8)});
    };
    const auto intent = makeRequest(GameTime(1, 7, 1), "budget", planner(10000));
    const auto opened = DecisionInvocation(intent, "run").invokeLocal(MerchantRestockPolicy(), registry, ledger,
        [] { return CommandId(1); });
    ASSERT_TRUE(opened.receipt.intent);
    parameters.existing_intent = opened.receipt.intent;
    const auto willing = makeRequest(GameTime(1, 7, 2), "low-markup", planner(0));
    EXPECT_NE(MerchantRestockPolicy().decide(willing).candidate_id, "pass");
    const auto strict = makeRequest(GameTime(1, 7, 2), "high-markup", planner(10000));
    EXPECT_EQ(MerchantRestockPolicy().decide(strict).candidate_id, "pass");
    ASSERT_EQ(strict.candidates().size(), 2u);
    parameters.constraints.channels.clear();
    const auto forbidden = makeRequest(GameTime(1, 7, 2), "no-wholesale", planner(0));
    EXPECT_EQ(forbidden.candidates().size(), 1u);
    EXPECT_EQ(MerchantRestockPolicy().decide(forbidden).candidate_id, "pass");
    parameters.constraints.channels = {TradeChannel::Wholesale};
    const auto alternate = DecisionInvocation(strict, "run").receive(registry, ledger, "run",
        {"decision.v1", strict.decisionId(), strict.inputHash(), strict.candidates().back().id, ReasonCode::Restock},
        [] { return CommandId(2); });
    EXPECT_EQ(alternate.receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.goodsBalance(store, wheat), Quantity(2));
    EXPECT_EQ(ledger.inventoryBookValue(store, wheat), Money(200));

    ObservationParameters end;
    end.purpose = "closing-price";
    end.constraints.channels = {TradeChannel::Retail};
    end.constraints.price_bounds.emplace(wheat, std::make_pair(Money(1), Money(300)));
    facts.stock = Quantity(2);
    facts.inventory_book = Money(200);
    const auto price = planMerchantNextPrice(1, facts, rules, traits(10000, 0));
    const auto proposal = makeDecisionRequest(registry, ledger,
        {"run", "tomorrow-price", store, GameTime(1, 12, 3), "end",
         {std::string(64, 'a'), "traits.v1", "offers.v1", "merchant.v1"}, end,
         {{"pass", PassAction{"unchanged"}}, {"price", price}}});
    const auto prepared = DecisionInvocation(proposal, "run").receive(registry, ledger, "run",
        {"decision.v1", proposal.decisionId(), proposal.inputHash(), "price", ReasonCode::PriceTarget}, {});
    EXPECT_EQ(prepared.receipt.status, ReceiptStatus::Prepared);
    EXPECT_EQ(ledger.quote(retail.id).unit_price, Money(120));
    EXPECT_TRUE(ledger.auditConservation());
}

} // namespace
