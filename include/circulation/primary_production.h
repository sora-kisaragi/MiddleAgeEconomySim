#pragma once

#include "circulation/production_plan.h"
#include "core/settlement_service.h"

namespace economy::circulation {

std::map<ActorId, PrimaryProductionRule> primaryProductionRules(const ValidatedSettings& settings);

struct PrimaryProductionCycle {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    std::map<ActorId, BusinessPlan> plans;
    std::map<ActorId, PrimaryProductionPlan> produced{};
};

} // namespace economy::circulation
