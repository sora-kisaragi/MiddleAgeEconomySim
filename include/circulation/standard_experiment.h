#pragma once

#include "core/economy_types.h"

#include <array>
#include <string_view>

namespace economy::circulation {

enum class VillageConditionId { Baseline, SupplyHalf, DemandHigher, SupplyHigher, Combined, LowLiquidity, PriceFloor, PriceFixed };

inline constexpr std::array<std::string_view, 8> village_condition_names{
    "B0", "S50", "D150", "O150", "SD", "L20", "PMIN", "PFIX"};

inline constexpr std::uint64_t first_intervention_day = 31;
inline constexpr std::uint64_t last_intervention_day = 60;

inline VillageConditionId villageCondition(std::string_view name) {
    const auto found = std::find(village_condition_names.begin(), village_condition_names.end(), name);
    if (found == village_condition_names.end()) throw std::invalid_argument("unknown standard village condition");
    return static_cast<VillageConditionId>(found - village_condition_names.begin());
}

inline std::string_view villageConditionName(VillageConditionId condition) {
    return village_condition_names.at(static_cast<std::size_t>(condition));
}

inline bool interventionActive(std::uint64_t day) noexcept {
    return day >= first_intervention_day && day <= last_intervention_day;
}

inline bool changesFoodNeed(VillageConditionId condition) noexcept {
    return condition == VillageConditionId::DemandHigher || condition == VillageConditionId::Combined;
}

inline Quantity experimentWheatCapacity(VillageConditionId condition, Quantity baseline, std::uint64_t day) {
    if (!interventionActive(day)) return baseline;
    switch (condition) {
        case VillageConditionId::SupplyHalf:
        case VillageConditionId::Combined:
        case VillageConditionId::PriceFloor:
        case VillageConditionId::PriceFixed:
            return Quantity(baseline.value() / 2);
        case VillageConditionId::SupplyHigher:
            return baseline.add(Quantity(baseline.value() / 2));
        default:
            return baseline;
    }
}

inline Money experimentPriceFloor(Money opening_reference) {
    const auto extra = opening_reference.value() / 5 + (opening_reference.value() % 5 != 0);
    return opening_reference.add(Money(extra));
}

} // namespace economy::circulation
