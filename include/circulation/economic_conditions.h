#pragma once

#include "circulation/life.h"
#include "core/settlement_journal.h"
#include "decision/decision_contract.h"

namespace economy::circulation {

struct FoodShortfallEvidence {
    Quantity initial_gap;
    bool permitted_quote;
    Quantity affordable_with_all_cash;
    Quantity edible_after_meal;
    Quantity blocked_by_search;
    Quantity blocked_by_policy;
    Quantity blocked_by_idle_sellers;
    Quantity blocked_by_handling;
    Quantity unavailable_stock;
};

using FoodShortfalls = std::map<FoodShortfallReason, Quantity>;
FoodShortfalls classifyFoodShortfall(const PersonDayState& meal, const FoodShortfallEvidence& evidence);

enum class OperationTransition { WentIdle, Resumed };

struct OperatingDayState {
    ActorId business;
    std::uint64_t day;
    OperatingStatus status;
    OperatingReason reason;
    Quantity activity;
    Quantity below_target;
    std::int64_t days_in_state;
    std::int64_t days_for_reason;
    std::optional<OperationTransition> transition;
};

OperatingDayState observeOperations(std::uint64_t day, const OperatingDayState& before, Quantity activity,
    Quantity target, OperatingReason idle_reason);

enum class VillageConditionChange { Impaired, Recovered };

struct VillageCondition {
    std::uint64_t day = 0;
    std::int64_t consecutive_below_half = 0;
    bool impaired = false;
    std::optional<VillageConditionChange> transition;
};

VillageCondition observeVillageCondition(std::uint64_t day, const VillageCondition& before, FoodTotals food);

struct OperationAssessment {
    OperatingDayState previous;
    Quantity target; // output units for a producer, handled units for a retailer
};

struct EconomyDay {
    std::map<ActorId, FoodShortfalls> shortage;
    std::map<ActorId, OperatingDayState> operations;
    VillageCondition village;
};

struct EconomicCycle {
    std::uint64_t day;
    std::map<ActorId, OperationAssessment> businesses;
    VillageCondition previous_village;
    std::optional<EconomyDay> result;
};

} // namespace economy::circulation
