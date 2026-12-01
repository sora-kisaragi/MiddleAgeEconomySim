#pragma once
#include "core/economy_types.h"
#include <vector>
namespace economy {
struct FiscalSetup { std::int64_t tax_basis_points=0; };
enum class IncomeKind { Wage, ProfitDistribution };
struct TaxSplit { Money gross; Money net; Money tax; Money cumulative_income; Money cumulative_tax; };
// Pure shared calculation used by salary and the trusted distribution bridge.
inline TaxSplit splitIncomeTax(Money previous_income,Money previous_tax,Money gross,std::int64_t bps) {
    if(bps<0 || bps>10000)throw std::invalid_argument("tax rate outside 0..10000 bps");
    const auto cumulative=previous_income.add(gross);
    const auto y=cumulative.value();
    const Money assessed((y/10000)*bps+((y%10000)*bps)/10000);
    const auto delta=assessed.subtract(previous_tax);
    return {gross,gross.subtract(delta),delta,cumulative,assessed};
}
struct IncomeTaxState { Money income{0}; Money tax{0}; };
struct IncomeEntry {
    CommandId command_id;GameTime time;IncomeKind kind;ActorId payer;ActorId recipient;
    Money gross;Money net;Money tax;Money cumulative_income;Money cumulative_tax;
};
enum class SpendingKind { LifeSupport, PublicWage, BusinessSubsidy };
struct SpendingRequest {
    ActorId recipient;SpendingKind kind;Money amount;std::int64_t need=0;
    friend bool operator==(const SpendingRequest& a,const SpendingRequest& b) {
        return a.recipient==b.recipient && a.kind==b.kind && a.amount==b.amount && a.need==b.need;
    }
};
struct GovernmentBudget {
    std::uint64_t day;Money opening_cash;Money configured_limit;Money limit;Money spent{0};
    std::vector<SpendingRequest> requests;bool executed=false;
};
struct SpendingEntry {
    CommandId command_id;GameTime time;ActorId recipient;SpendingKind kind;
    Money requested;Money paid;Money unmet;
};
}
