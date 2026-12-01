#pragma once
#include "core/economy_types.h"

namespace economy {

enum class LoanState { Active, Due, Overdue, Repaid, WrittenOff };
struct LoanRecord {
    LoanId id;
    ActorId lender;
    ActorId borrower;
    Money original_principal;
    Money principal;
    Money accrued_interest;
    std::int64_t rate_basis_points;
    std::uint64_t start_day;
    std::uint64_t due_day;
    std::uint64_t last_accrual_day;
    LoanState state = LoanState::Active;
    std::int64_t grace_days = 7;
    Money total_interest_accrued{0};
    Money principal_repaid{0};
    Money interest_repaid{0};
    Money principal_written_off{0};
    Money interest_written_off{0};
};

// Exact floor(P*r*k/300000), without floating point or overflowing P*r.
// Binary long multiplication keeps quotient <= INT64_MAX and remainder < d.
// A too-large 30-day result is rejected when the loan is originated.
inline Money cumulativeLoanInterest(Money principal, std::int64_t rate_basis_points,
                                    std::uint64_t elapsed_days) {
    if (rate_basis_points < 0) throw std::invalid_argument("negative contract rate");
    constexpr std::int64_t denominator = 300000;
    std::int64_t quotient = 0, remainder = 0;
    const auto whole = principal.value() / denominator;
    const auto fraction = principal.value() % denominator;
    const auto rate = static_cast<std::uint64_t>(rate_basis_points);
    for (int bit = 62; bit >= 0; --bit) {
        quotient = checkedMultiply(quotient, 2);
        remainder *= 2; // < 2*d
        if ((rate >> bit) & 1U) {
            quotient = checkedAdd(quotient, whole);
            remainder += fraction; // < 3*d
        }
        quotient = checkedAdd(quotient, remainder / denominator);
        remainder %= denominator;
    }
    const auto days = static_cast<std::int64_t>(std::min<std::uint64_t>(elapsed_days,30));
    return Money(checkedAdd(checkedMultiply(quotient,days), remainder * days / denominator));
}

} // namespace economy
