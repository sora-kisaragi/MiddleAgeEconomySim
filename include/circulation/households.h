#pragma once

#include "circulation/economic_conditions.h"
#include "decision/household_food.h"

namespace economy::circulation {

struct RetailListing {
    ActorId seller;
    ProductId product;
    Money price;
    std::uint64_t version;
};

// Phase-8 read-only evidence of the quoted basket, distinct from settlement.
struct FoodBudgetObservation {
    Quantity need_to_buy;
    std::optional<Money> reference_cost; // unlimited stock, no handling or cash limit
    Money opening_cash;
    bool has_priced_offer;
    bool has_stock;
    bool has_seller_capacity;
};

struct FoodPurchases {
    std::optional<IntentId> intent;
    Money spending{0};
    Quantity secured{0};
    std::size_t orders = 0;
    std::vector<SettlementReason> rejected_orders;
    Quantity capacity_blocked{0};
    bool search_limit_reached = false;
    std::optional<FoodShortfallEvidence> evidence;
    std::optional<FoodBudgetObservation> budget_observation{};
};

struct HouseholdCycle {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    const ValidatedSettings& settings;
    Money maximum_cash_reserve;
    std::size_t plan_search_limit;
    std::size_t max_orders_per_household;
    std::vector<RetailListing> retail;
    std::map<ActorId, LifeState> people;
    std::map<ActorId, FoodPurchases> purchases{};
    std::map<ActorId, CompletedLifeDay> meals{};
    const IDecisionPolicy* policy = nullptr;
    bool observe_food_budget = false;
};

std::map<ProductId, Quantity> selectMeal(const std::map<ProductId, Quantity>& inventory, Quantity need,
    const FoodChoiceSettings& settings, const Personality& personality);

} // namespace economy::circulation
