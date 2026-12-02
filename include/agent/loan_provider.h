#pragma once
#include "agent.h"
#include "market/loan.h"

class LoanProvider : public Agent {
public:
    // Integer basis points for the complete 30-day contract, not a daily rate.
    std::int64_t contract_rate_basis_points = 500;
    std::int64_t grace_days = 7;
    bool provideLoan(Agent* borrower, std::int64_t amount, unsigned int phase = 6) {
        if (!borrower || borrower == this || !id || !borrower->id || !runtime_goods ||
            borrower->runtime_goods != runtime_goods || amount <= 0 || contract_rate_basis_points < 0) return false;
        return runtime_goods->originateLoan(*id,*borrower->id,amount,contract_rate_basis_points,grace_days,phase);
    }
    std::vector<economy::LoanRecord> activeLoans() const {
        std::vector<economy::LoanRecord> result;
        if (runtime_goods && id) for (const auto& loan : runtime_goods->loans())
            if (loan.lender == *id && loan.state != economy::LoanState::Repaid &&
                loan.state != economy::LoanState::WrittenOff) result.push_back(loan);
        return result;
    }
};
