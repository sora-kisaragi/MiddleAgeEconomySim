#pragma once
#include "core/economy_types.h"
#include <optional>
#include <vector>
#include <algorithm>
namespace economy {
// Exact floor(cost * issued / owned), 0 <= issued <= owned, without a wide integer extension.
inline Money proportionalCost(Money cost,Quantity issued,Quantity owned) {
    const auto d=owned.value(),n=issued.value();
    if(d==0 || n>d)throw std::invalid_argument("cost issue exceeds owned quantity");
    if(n==d)return cost;
    std::int64_t quotient=0,remainder=0;
    const auto whole=cost.value()/d,fraction=cost.value()%d;
    for(int bit=62;bit>=0;--bit) {
        quotient=checkedMultiply(quotient,2);
        if(remainder>=d-remainder) {remainder-=d-remainder;quotient=checkedAdd(quotient,1);}
        else remainder+=remainder;
        if((static_cast<std::uint64_t>(n)>>bit)&1U) {
            quotient=checkedAdd(quotient,whole);
            if(remainder>=d-fraction) {remainder-=d-fraction;quotient=checkedAdd(quotient,1);}
            else remainder+=fraction;
        }
    }
    return Money(quotient);
}
inline std::int64_t checkedSignedAdd(std::int64_t a,std::int64_t b) {
    if((b>0 && a>std::numeric_limits<std::int64_t>::max()-b) ||
       (b<0 && a<std::numeric_limits<std::int64_t>::min()-b))throw std::overflow_error("signed accounting overflow");
    return a+b;
}
// Cancel opposite signs before adding, so a compound transaction may have
// individually large debits and credits while its final signed result fits.
inline std::int64_t exactSignedSum(const std::vector<std::int64_t>& terms) {
    std::vector<std::uint64_t> plus,minus;
    for(const auto n:terms) {
        if(n>=0)plus.push_back(static_cast<std::uint64_t>(n));
        else minus.push_back(static_cast<std::uint64_t>(-(n+1))+1);
    }
    std::size_t p=0,m=0;
    while(p<plus.size() && m<minus.size()) {
        const auto cancelled=std::min(plus[p],minus[m]);plus[p]-=cancelled;minus[m]-=cancelled;
        if(!plus[p])++p;
        if(!minus[m])++m;
    }
    const bool negative=m<minus.size();const auto& left=negative?minus:plus;
    const auto limit=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())+(negative?1U:0U);
    std::uint64_t magnitude=0;
    for(auto i=negative?m:p;i<left.size();++i) {
        if(left[i]>limit-magnitude)throw std::overflow_error("signed accounting result overflow");
        magnitude+=left[i];
    }
    if(negative && magnitude==limit)return std::numeric_limits<std::int64_t>::min();
    return negative?-static_cast<std::int64_t>(magnitude):static_cast<std::int64_t>(magnitude);
}
struct ToolWearBasis {Money original_cost{0};Money charged{0};};
enum class AccountingKind { Sale,CostOfSales,Wage,Wear,InventoryLoss,InterestExpense,InterestIncome,
    BusinessSubsidy,ForgivenPrincipal,ForgivenInterest,BadDebtPrincipal,BadDebtInterest,Distribution,OperatingCash };
struct AccountingTotals {
    Money sales{0},cost_of_sales{0},wages{0},wear{0},inventory_loss{0},interest_expense{0},interest_income{0},
        subsidies{0},forgiven_principal{0},forgiven_interest{0},bad_debt_principal{0},bad_debt_interest{0},distributions{0},opening_capital{0};
    std::int64_t profit=0,operating_cash_flow=0;
    std::int64_t undistributedProfit() const {return checkedSignedAdd(profit,-distributions.value());}
};
struct AccountingEntry {
    CommandId command_id;GameTime time;ActorId actor;AccountingKind kind;Money amount;
    std::int64_t profit_delta=0,operating_cash_delta=0;
};
enum class CostEntryKind { Purchase,Sale,MaterialInput,Production,TransferOut,TransferIn,Consumption,Disposal,Wear };
struct CostEntry {
    CommandId command_id;GameTime time;ActorId actor;ProductId product;CostEntryKind kind;
    Quantity quantity;Money cost;std::optional<ToolId> tool=std::nullopt;
};
}
