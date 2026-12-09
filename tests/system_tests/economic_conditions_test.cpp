#include "circulation/economic_conditions.h"
#include "circulation/fixture.h"
#include "circulation/households.h"
#include "circulation/merchant_handling.h"
#include "core/runtime_goods.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

PersonDayState meal(std::int64_t need, std::int64_t fulfilled) {
    return {ActorId(1), 1, Quantity(4), Quantity(need), Quantity(fulfilled), Quantity(fulfilled),
            Quantity(need - fulfilled), 0, 0, Quantity(4)};
}

TEST(EconomicConditionsTest, AssignsCashAndStockOnceWithoutTreatingUnclassifiedAsStock) {
    FoodShortfallEvidence lower{Quantity(2), true, Quantity(1), Quantity(0), Quantity(0),
        Quantity(0), Quantity(0), Quantity(0), Quantity(2)};
    const auto both = classifyFoodShortfall(meal(2, 0), lower);
    EXPECT_EQ(both.at(FoodShortfallReason::CashShortage), Quantity(1));
    EXPECT_EQ(both.at(FoodShortfallReason::StockShortage), Quantity(1));
    lower.affordable_with_all_cash = Quantity(2);
    EXPECT_EQ(classifyFoodShortfall(meal(2, 0), lower), (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(2)}}));
    lower.unavailable_stock = Quantity(0);
    EXPECT_THROW(classifyFoodShortfall(meal(2, 0), lower), std::logic_error);
    lower.blocked_by_policy = Quantity(2);
    EXPECT_EQ(classifyFoodShortfall(meal(2, 0), lower), (FoodShortfalls{{FoodShortfallReason::PolicyChoice, Quantity(2)}}));
    lower.permitted_quote = false;
    EXPECT_EQ(classifyFoodShortfall(meal(2, 0), lower), (FoodShortfalls{{FoodShortfallReason::NoSeller, Quantity(2)}}));
}

class AlwaysPass final : public IDecisionPolicy {
public:
    DecisionResponse decide(const DecisionRequest& request) const override {
        return {"decision.v1", request.decisionId(), request.inputHash(), "pass", ReasonCode::NoAction};
    }
};

struct ShoppingLedger {
    std::size_t orders = 0;
    Quantity projected_demand{0};
    Quantity purchased{0};
    Money cash{0};
    std::optional<SettlementReason> last_order;
    std::optional<ActorId> seller;
};

FoodShortfalls observeShopping(std::int64_t cash_opening, std::int64_t low_price, std::int64_t stocked_units,
                               std::size_t search_limit, bool pass, bool has_quotes = true,
                               std::int64_t handling = 4, bool mixed_food = false,
                               ShoppingLedger* evidence = nullptr, const char* buyer_key = "p0") {
    auto fixture = fourPersonFixture();
    const auto buyer = fixture.registry.actorByKey(buyer_key).id;
    const auto owner = fixture.registry.actorByKey("p3").id;
    const auto empty = fixture.registry.actorByKey("merchant").id;
    const auto stocked = fixture.registry.addBusiness("stocked", "Stocked store", owner, true);
    auto config = fixture.settings.values();
    config.merchants.emplace(stocked, Merchant{handling, 6, 2});
    const auto settings = validateSettings(fixture.registry, config);
    const auto wheat = config.products.wheat, bread = config.products.bread;
    auto goods = fixture.goodsSetup();
    if (stocked_units) goods.balances.emplace(std::make_pair(stocked, wheat), Quantity(stocked_units));
    if (mixed_food) goods.balances.emplace(std::make_pair(stocked, bread), Quantity(1));
    goods.merchant_units_per_labor = merchantHandlingRules(settings);
    auto money = fixture.opening_cash;
    money.insert_or_assign(fixture.registry.accountFor(buyer).id, Money(cash_opening));
    RuntimeGoods runtime(fixture.registry, goods, fixture.product_labels, money, fixture.fiscal);
    const AlwaysPass decline;
    HouseholdCycle homes{1, "run", std::string(64, 'a'), settings, Money(0), 20, search_limit,
        {}, {{buyer, LifeState::fromSettings(settings, buyer)}}};
    if (has_quotes) homes.retail = {{empty, wheat, Money(low_price), 1}, {stocked, wheat, Money(mixed_food ? 1 : 2), 1}};
    if (mixed_food) homes.retail.push_back({stocked, bread, Money(2), 1});
    if (pass) homes.policy = &decline;
    if (evidence) runtime.enableDecisions(homes.run_id, homes.config_hash);
    runtime.beginDay(1);
    runtime.beginDay();
    if (!runtime.startLaborDay({{buyer, Quantity(8)}, {owner, Quantity(8)}}) || !runtime.ownerWork(stocked, 1, 3)) {
        throw std::logic_error("fixture failed to allocate shop labor");
    }
    runtime.openRetailQuotes(homes);
    if (evidence) {
        runtime.beginDecisionDay(1);
        runtime.decisionOrder(8, {buyer});
    }
    const auto purchase = runtime.buyHouseholdFood(homes, buyer, std::set<ActorId>{});
    if (evidence) {
        const auto orders = runtime.ledger().orderHistory();
        evidence->orders = orders.size();
        evidence->projected_demand = runtime.ledger().productDemand(wheat, 1);
        evidence->purchased = runtime.ledger().goodsBalance(buyer, wheat);
        evidence->cash = Money(runtime.cash(buyer));
        if (!orders.empty()) {
            evidence->last_order = orders.back().reason;
            const auto order = runtime.ledger().order(orders.back().event.order_id);
            evidence->seller = runtime.ledger().quote(order.quote_id).seller;
        }
        runtime.decisionOrder(9, {buyer});
    }
    const auto meal = runtime.eatHouseholdMeal(homes, buyer);
    return runtime.observeEconomyDay({1, {}, {}, {}}, {{buyer, purchase}}, {{buyer, meal}}, homes).shortage.at(buyer);
}

TEST(EconomicConditionsTest, DecisionSearchPreservesOneAffordableUnfilledFoodOrder) {
    ShoppingLedger affordable;
    EXPECT_EQ(observeShopping(4, 2, 0, 5, false, true, 4, false, &affordable),
        (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(2)}}));
    EXPECT_EQ(affordable.orders, 1u);
    EXPECT_EQ(affordable.last_order, SettlementReason::InsufficientGoods);
    EXPECT_EQ(affordable.projected_demand, Quantity(2));
    EXPECT_EQ(affordable.purchased, Quantity(0));
    EXPECT_EQ(affordable.cash, Money(4));

    ShoppingLedger another_buyer;
    EXPECT_EQ(observeShopping(4, 2, 0, 5, false, true, 4, false, &another_buyer, "p1"),
        (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(2)}}));
    EXPECT_EQ(another_buyer.orders, 1u);
    EXPECT_EQ(another_buyer.projected_demand, Quantity(2));
    EXPECT_EQ(another_buyer.cash, Money(4));
    ASSERT_TRUE(affordable.seller);
    ASSERT_TRUE(another_buyer.seller);
    EXPECT_NE(affordable.seller, another_buyer.seller);

    ShoppingLedger cheaper_empty;
    EXPECT_EQ(observeShopping(1, 1, 2, 5, false, true, 4, false, &cheaper_empty),
        (FoodShortfalls{{FoodShortfallReason::CashShortage, Quantity(1)},
                        {FoodShortfallReason::StockShortage, Quantity(1)}}));
    EXPECT_EQ(cheaper_empty.orders, 1u);
    EXPECT_EQ(cheaper_empty.last_order, SettlementReason::InsufficientGoods);
    EXPECT_EQ(cheaper_empty.projected_demand, Quantity(1));
    EXPECT_EQ(cheaper_empty.purchased, Quantity(0));
    EXPECT_EQ(cheaper_empty.cash, Money(1));

    ShoppingLedger unaffordable;
    EXPECT_EQ(observeShopping(1, 2, 0, 5, false, true, 4, false, &unaffordable),
        (FoodShortfalls{{FoodShortfallReason::CashShortage, Quantity(2)}}));
    EXPECT_EQ(unaffordable.orders, 0u);
    EXPECT_EQ(unaffordable.projected_demand, Quantity(0));
    EXPECT_EQ(unaffordable.cash, Money(1));

    ShoppingLedger stocked;
    EXPECT_TRUE(observeShopping(4, 2, 2, 5, false, true, 4, false, &stocked).empty());
    EXPECT_EQ(stocked.orders, 1u);
    EXPECT_EQ(stocked.last_order, SettlementReason::None);
    EXPECT_EQ(stocked.projected_demand, Quantity(2));
    EXPECT_EQ(stocked.purchased, Quantity(2));
    EXPECT_EQ(stocked.cash, Money(0));
}

TEST(EconomicConditionsTest, UsesTheSameOpeningBudgetWithAndWithoutStock) {
    EXPECT_EQ(observeShopping(2, 1, 1, 5, false), (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(1)}}));
    EXPECT_EQ(observeShopping(2, 2, 0, 5, false),
        (FoodShortfalls{{FoodShortfallReason::CashShortage, Quantity(1)}, {FoodShortfallReason::StockShortage, Quantity(1)}}));
    EXPECT_EQ(observeShopping(4, 2, 0, 5, false), (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(2)}}));
    EXPECT_EQ(observeShopping(4, 2, 0, 5, false, false), (FoodShortfalls{{FoodShortfallReason::NoSeller, Quantity(2)}}));
}

TEST(EconomicConditionsTest, OnlyFeasiblePurchasesCanBeDeclinedOrCutOff) {
    EXPECT_EQ(observeShopping(4, 2, 1, 1, false), (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(1)}}));
    EXPECT_EQ(observeShopping(4, 2, 0, 5, true), (FoodShortfalls{{FoodShortfallReason::StockShortage, Quantity(2)}}));
    EXPECT_EQ(observeShopping(4, 2, 1, 5, true),
        (FoodShortfalls{{FoodShortfallReason::PolicyChoice, Quantity(1)}, {FoodShortfallReason::StockShortage, Quantity(1)}}));
    EXPECT_EQ(observeShopping(4, 2, 2, 5, true), (FoodShortfalls{{FoodShortfallReason::PolicyChoice, Quantity(2)}}));
}

TEST(EconomicConditionsTest, OffersShareStoreCapacityWhileFoodEquivalenceRemainsDistinct) {
    EXPECT_EQ(observeShopping(4, 2, 2, 5, true, true, 1),
        (FoodShortfalls{{FoodShortfallReason::PolicyChoice, Quantity(1)}, {FoodShortfallReason::HandlingLimit, Quantity(1)}}));
    EXPECT_EQ(observeShopping(2, 1, 1, 5, true, true, 1, true),
        (FoodShortfalls{{FoodShortfallReason::PolicyChoice, Quantity(2)}}));
}

TEST(EconomicConditionsTest, ConsumptionAndEarlyStopTakeExactlyTheRemainingAffectedPortion) {
    const FoodShortfallEvidence evidence{Quantity(6), true, Quantity(5), Quantity(1), Quantity(1),
        Quantity(1), Quantity(1), Quantity(3), Quantity(8)};
    const auto counted = classifyFoodShortfall(meal(8, 1), evidence);
    EXPECT_EQ(counted.at(FoodShortfallReason::ConsumptionChoice), Quantity(1));
    EXPECT_EQ(counted.at(FoodShortfallReason::CashShortage), Quantity(1));
    EXPECT_EQ(counted.at(FoodShortfallReason::SearchLimit), Quantity(1));
    EXPECT_EQ(counted.at(FoodShortfallReason::PolicyChoice), Quantity(1));
    EXPECT_EQ(counted.at(FoodShortfallReason::IdleSeller), Quantity(1));
    EXPECT_EQ(counted.at(FoodShortfallReason::HandlingLimit), Quantity(2));
    EXPECT_FALSE(counted.count(FoodShortfallReason::StockShortage));
}

TEST(EconomicConditionsTest, EmitsTransitionsOnlyAfterTheActualActivityChanges) {
    OperatingDayState current{ActorId(1), 0, OperatingStatus::Active, OperatingReason::Plan, Quantity(0),
        Quantity(0), 0, 0, {}};
    current = observeOperations(1, current, Quantity(0), Quantity(4), OperatingReason::Cash);
    EXPECT_EQ(current.transition, OperationTransition::WentIdle);
    EXPECT_EQ(current.below_target, Quantity(4));
    current = observeOperations(2, current, Quantity(0), Quantity(4), OperatingReason::Labor);
    EXPECT_FALSE(current.transition);
    EXPECT_EQ(current.days_in_state, 2);
    EXPECT_EQ(current.days_for_reason, 1);
    current = observeOperations(3, current, Quantity(1), Quantity(4), OperatingReason::Labor);
    EXPECT_EQ(current.transition, OperationTransition::Resumed);
    EXPECT_EQ(current.below_target, Quantity(3));
    current = observeOperations(4, current, Quantity(3), Quantity(4), OperatingReason::Materials);
    EXPECT_FALSE(current.transition);
}

TEST(EconomicConditionsTest, ImpairmentNeedsFourteenDaysBelowHalfAndEndsOnTheFirstRecoveredDay) {
    VillageCondition state;
    for (std::uint64_t day = 1; day <= 13; ++day) {
        state = observeVillageCondition(day, state, {Quantity(49), Quantity(100)});
        EXPECT_FALSE(state.impaired);
        EXPECT_FALSE(state.transition);
    }
    state = observeVillageCondition(14, state, {Quantity(49), Quantity(100)});
    EXPECT_EQ(state.transition, VillageConditionChange::Impaired);
    EXPECT_EQ(state.consecutive_below_half, 14);
    state = observeVillageCondition(15, state, {Quantity(50), Quantity(101)});
    EXPECT_TRUE(state.impaired);
    EXPECT_FALSE(state.transition);
    state = observeVillageCondition(16, state, {Quantity(50), Quantity(100)});
    EXPECT_EQ(state.transition, VillageConditionChange::Recovered);
    EXPECT_EQ(state.consecutive_below_half, 0);
    EXPECT_FALSE(observeVillageCondition(17, state, {Quantity(50), Quantity(100)}).transition);
}

} // namespace
