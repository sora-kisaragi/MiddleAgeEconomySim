#pragma once

#include "circulation/production_plan.h"
#include "core/settlement_service.h"

namespace economy::circulation {

std::map<ActorId, DatedProductionRule> processingProductionRules(const ValidatedSettings& settings);

struct ProcessingCycle {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    std::map<ActorId, BusinessPlan> plans;
    std::map<ActorId, DatedProductionPlan> produced{};
};

} // namespace economy::circulation
