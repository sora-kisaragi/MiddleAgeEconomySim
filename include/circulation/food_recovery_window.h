#pragma once

#include "core/economy_types.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace economy::circulation {

struct CommittedFoodPoint {
    std::uint64_t day;
    Quantity need;
    Quantity fulfilled;
};

struct FoodRecoveryWindow {
    std::uint64_t observed_through;
    std::optional<std::uint64_t> first_shortfall{};
    std::optional<std::uint64_t> first_full_after_shortfall{};
    std::optional<std::uint64_t> first_sustained_full{};
    std::optional<std::uint64_t> first_relapse{};
    std::uint64_t longest_full_run = 0;
    std::uint64_t longest_full_run_after_shortfall = 0;

    bool first_full_right_censored() const noexcept {
        return first_shortfall.has_value() && !first_full_after_shortfall;
    }
    bool first_relapse_right_censored() const noexcept {
        return first_full_after_shortfall.has_value() && !first_relapse;
    }
};

// Caller supplies the consecutive committed days of the observation window, for one resident.
// The sustained span is a descriptive study parameter, not a settlement or acceptance rule.
inline FoodRecoveryWindow measureFoodRecovery(const std::vector<CommittedFoodPoint>& days,
                                              std::uint64_t sustained_span) {
    if (days.empty() || !sustained_span) throw std::invalid_argument("recovery window needs observations and a span");
    FoodRecoveryWindow result{days.back().day};
    std::uint64_t previous = 0, run = 0;
    for (const auto& point : days) {
        if (!point.day || !point.need.value() || point.fulfilled.value() > point.need.value() ||
            (previous && (previous == std::numeric_limits<std::uint64_t>::max() || point.day != previous + 1))) {
            throw std::invalid_argument("recovery window requires consecutive committed meals and valid quantities");
        }
        previous = point.day;
        if (!(point.fulfilled == point.need)) {
            if (!result.first_shortfall) result.first_shortfall = point.day;
            if (result.first_full_after_shortfall && !result.first_relapse) result.first_relapse = point.day;
            run = 0;
        } else {
            ++run;
            result.longest_full_run = std::max(result.longest_full_run, run);
            if (result.first_shortfall) {
                if (!result.first_full_after_shortfall) result.first_full_after_shortfall = point.day;
                result.longest_full_run_after_shortfall = std::max(result.longest_full_run_after_shortfall, run);
                if (run == sustained_span && !result.first_sustained_full) result.first_sustained_full = point.day;
            }
        }
    }
    return result;
}

} // namespace economy::circulation
