#pragma once

#include "decision/decision_observation.h"
#include "decision/decision_policy.h"

namespace economy {

struct FoodChoiceSettings {
    ProductId wheat;
    ProductId bread;
    Quantity wheat_value;
    Quantity bread_value;
    Money maximum_reserve;
    // Bound the exact integer search. The driver supplies its versioned limit.
    std::size_t plan_search_limit;
};

enum class FoodPlanStatus { Satisfied, Complete, InsufficientStock, InsufficientFunds, UnitLimit, SearchLimit };

struct FoodOrderChoice {
    QuoteId quote;
    ProductId product;
    Quantity quantity;
    Money cost;
};

struct HouseholdFoodPlan {
    FoodPlanStatus status;
    Quantity secured_credit;
    Quantity remaining_need;
    Quantity purchase_credit;
    Money budget;
    Money preference_spend_ceiling;
    Money cost;
    std::vector<FoodOrderChoice> orders;
};

struct FoodIntentPreference {
    IntentId intent;
    Money total_spend_ceiling;
};

HouseholdFoodPlan planHouseholdFood(const Observation& observation, const FoodChoiceSettings& settings,
                                    const Personality& personality,
                                    std::optional<FoodIntentPreference> preference = {});

// For an unopened objective, propose the single shared food intent. For an
// existing intent, offer only the next order from the current plan and PASS.
std::vector<Candidate> householdFoodCandidates(const Observation& observation, const HouseholdFoodPlan& plan);

struct HouseholdFoodRequest {
    DecisionRequest decision;
    // Associate this with the IntentId returned by the budget command.
    Money preference_spend_ceiling;
};

HouseholdFoodRequest makeHouseholdFoodRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, const FoodChoiceSettings& settings, std::optional<FoodIntentPreference> preference = {});

class HouseholdFoodPolicy final : public IDecisionPolicy {
public:
    DecisionResponse decide(const DecisionRequest& request) const override;
};

} // namespace economy
