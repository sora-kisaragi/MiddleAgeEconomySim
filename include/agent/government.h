#ifndef GOVERNMENT_H
#define GOVERNMENT_H

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include "agent.h"
#include "person.h"
#include "../market/business.h"

class Government : public Agent {
public:
    int tax_rate; // Day0 fixed-rate input; changing this cannot alter a bound runtime
    std::int64_t daily_budget=1000;
    std::vector<economy::SpendingRequest> spending_requests;
    float approval_rating;
    std::vector<std::string> policies;
    std::map<std::string, float> sector_subsidies;

    Government() : tax_rate(10), approval_rating(50.0f) {}

    // Balance taxation is retired. Salary/distribution withhold at settlement.
    bool collectTax(Person*) {return false;}
    bool collectTax(Business*) {return false;}
    bool freezeBudget(const std::vector<Business>& businesses) {
        if(!runtime_goods || !id)return false;
        auto plan=spending_requests;
        for(const auto& business:businesses) {
            const auto found=sector_subsidies.find(business.sector);
            if(found==sector_subsidies.end())continue;
            const auto amount=found->second;
            if(!std::isfinite(amount) || amount<0 || static_cast<double>(amount)>=9223372036854775808.0 || !business.id)return false;
            if(amount>=1)plan.push_back({*business.id,economy::SpendingKind::BusinessSubsidy,economy::Money(static_cast<std::int64_t>(amount)),0});
        }
        return runtime_goods->freezeGovernmentBudget(daily_budget,plan);
    }
    bool spendBudget() {return runtime_goods && runtime_goods->spendGovernmentBudget();}

    bool implementPolicy(const std::string& policy, Business* target) {
        if (!target) return false;

        if (policy == "subsidy") return false; // configure a day-start budget plan
        if (policy == "price_control") {
            if (target->price > 0) {
                policies.push_back(policy);
                target->price = (target->price / 10) * 9 + (target->price % 10) * 9 / 10;
                approval_rating = std::clamp(approval_rating + 3.0f, 0.0f, 100.0f); // 価格統制による即時の承認率上昇
                return true;
            }
        }
        return false;
    }

    void updateApprovalRating() {
        // 税率の影響を評価（15%を超える分について）
        if (tax_rate > 15) {
            approval_rating -= (tax_rate - 15) * 2.0f;
        }
        
        // 承認率の範囲制限
        if (approval_rating > 100.0f) approval_rating = 100.0f;
        if (approval_rating < 0.0f) approval_rating = 0.0f;
    }
};

#endif // GOVERNMENT_H
