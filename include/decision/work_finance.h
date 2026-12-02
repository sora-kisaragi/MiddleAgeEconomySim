#pragma once

#include "decision/decision_observation.h"
#include "decision/decision_policy.h"

namespace economy {

struct TraitRange {
    std::int64_t minimum;
    std::int64_t maximum;
};

enum class WorkPlanStatus { Ready, NoCapacity, NoOffer, PayrollShort, NoTakeHome, SearchLimit };

struct JobAvailability {
    ObservedJobOffer offer;
    Quantity funded_slots;
};

struct WorkSelection {
    WorkPlanStatus status;
    std::optional<AcceptJobAction> action;
    Money take_home{0};
};

WorkSelection chooseEmployment(ActorId worker, Quantity capacity, const std::vector<JobAvailability>& offers,
                               IncomeTaxState tax, std::int64_t tax_bps, std::optional<ActorId> previous_employer,
                               std::int64_t loyalty_bps, std::size_t search_limit);
DecisionRequest makeEmploymentRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, TraitRange job_loyalty_bps, std::size_t search_limit);
std::optional<PostJobAction> planPosting(ActorId employer, Quantity remaining_plan, Quantity configured_slots,
                                         Money wage_per_slot, Money wage_budget, Money cash, std::string role);

std::optional<CapitalContributionAction> planContribution(ActorId owner, ActorId business, Money cash,
    Money food_cost, Money business_gap, TraitRange household_reserve, const Personality& personality);

struct RecurringNetFlow {
    Money regular_receipts;
    Money necessary_expenses;
    std::uint64_t days;
    Money initial_daily_surplus;
};

struct BorrowingLimits {
    Money maximum_principal;
    TraitRange borrower_limit_bps;
    std::int64_t lender_limit_bps;
};

enum class BorrowPlanStatus { Ready, NoGap, Ineligible, NoOffer, NoRepaymentCapacity };

struct BorrowPlan {
    BorrowPlanStatus status;
    Money gap;
    Money existing_due;
    std::vector<RequestLoanAction> candidates;
};

BorrowPlan planBorrowing(ActorId borrower, std::uint64_t day, const Observation& observation, Money required_cash,
    Money expected_take_home, RecurringNetFlow flow, const BorrowingLimits& limits, const Personality& personality);

DecisionRequest makeBorrowingRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, Money required_cash, Money expected_take_home,
    RecurringNetFlow flow, const BorrowingLimits& limits);

std::optional<DistributeAction> planDistribution(ActorId owner, Money cash, Money settlement_limit,
    Money frozen_reserve, Money tomorrow_cost, TraitRange additional_reserve, const Personality& personality);

} // namespace economy
