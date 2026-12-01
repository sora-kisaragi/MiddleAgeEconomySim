#pragma once
#ifndef LOAN_PROVIDER_H
#define LOAN_PROVIDER_H

#include <cmath>
#include <vector>
#include "agent.h"
#include "../market/loan.h"

class LoanProvider : public Agent {
public:
    float base_interest_rate;
    std::vector<Loan> active_loans;

    LoanProvider() : base_interest_rate(0.05f) {}

    bool provideLoan(Agent* borrower, int64_t amount) {
        if (!borrower || borrower == this || !id.has_value() || !borrower->id.has_value() || amount <= 0 ||
            !std::isfinite(base_interest_rate) || base_interest_rate < 0) return false;
        if (cash() < amount || borrower->cash() > std::numeric_limits<int64_t>::max() - amount) {
            return false;
        }

        Loan loan;
        loan.lender_id = id;
        loan.borrower_id = borrower->id;
        loan.amount = amount;
        loan.interest_rate = base_interest_rate;
        loan.days_remaining = 30;  // 30日の融資期間
        loan.defaulted = false;

        active_loans.push_back(loan);
        try {
            if (!transferMoneyTo(borrower, amount)) {
                active_loans.pop_back();
                return false;
            }
        } catch (...) {
            active_loans.pop_back();
            throw;
        }

        return true;
    }

    bool collectInterest() {
        bool all_collected = true;
        for (auto& loan : active_loans) {
            if (loan.defaulted) continue;

            Agent* borrower = loan.borrower_id ? findBorrower(*loan.borrower_id) : nullptr;
            if (!borrower) {
                loan.defaulted = true;
                all_collected = false;
                continue;
            }

            int64_t interest = static_cast<int64_t>(loan.amount * loan.interest_rate);
            if (borrower->cash() < interest) {
                loan.defaulted = true;
                all_collected = false;
                continue;
            }

            if (!borrower->transferMoneyTo(this, interest)) { all_collected = false; continue; }
            loan.days_remaining--;
        }
        return all_collected;
    }

private:
    Agent* findBorrower(economy::ActorId /*borrower_id*/) {
        // この実装は後で適切なものに置き換える必要がある
        return nullptr;
    }
};

#endif // LOAN_PROVIDER_H
