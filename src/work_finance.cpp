#include "decision/work_finance.h"

#include <array>
#include <limits>
#include <tuple>

namespace economy {
namespace {

// 63-bit take-home × 63-bit labor × 14-bit basis points fits in five
// 32-bit words. Each multiply/add is carried in a single unsigned word.
using Product = std::array<std::uint32_t, 5>;

Product product(std::uint64_t left, std::uint64_t right, std::uint32_t factor) {
    Product value{};
    constexpr auto mask = std::numeric_limits<std::uint32_t>::max();
    for (unsigned a = 0; a < 2; ++a) {
        std::uint64_t carry = 0;
        for (unsigned b = 0; b < 2; ++b) {
            const auto cell = ((left >> (a * 32)) & mask) * ((right >> (b * 32)) & mask) + value[a + b] + carry;
            value[a + b] = static_cast<std::uint32_t>(cell);
            carry = cell >> 32;
        }
        value[a + 2] = static_cast<std::uint32_t>(carry);
    }
    std::uint64_t carry = 0;
    for (auto& word : value) {
        const auto cell = static_cast<std::uint64_t>(word) * factor + carry;
        word = static_cast<std::uint32_t>(cell);
        carry = cell >> 32;
    }
    std::reverse(value.begin(), value.end());
    return value;
}

struct ScoredJob {
    AcceptJobAction action;
    ActorId employer;
    Money net;
};

int unitRate(const ScoredJob& left, const ScoredJob& right, std::uint32_t right_bps = 10000) {
    const auto a = product(left.net.value(), right.action.labor.value(), 10000);
    const auto b = product(right.net.value(), left.action.labor.value(), right_bps);
    return a < b ? -1 : b < a ? 1 : 0;
}

bool preferred(const ScoredJob& left, const ScoredJob& right) {
    const auto rate = unitRate(left, right);
    if (rate != 0) return rate > 0;
    if (left.net.value() != right.net.value()) return left.net.value() > right.net.value();
    return std::tie(left.employer, left.action.offer) < std::tie(right.employer, right.action.offer);
}

Money dailySurplus(RecurringNetFlow flow) {
    if (flow.days == 0) {
        if (flow.regular_receipts.value() || flow.necessary_expenses.value()) {
            throw std::invalid_argument("zero-day forecast cannot include recurring history");
        }
        return flow.initial_daily_surplus;
    }
    if (flow.days > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument("too many recurring income days");
    }
    const auto net = std::max<std::int64_t>(0, flow.regular_receipts.value() - flow.necessary_expenses.value());
    return Money(net / static_cast<std::int64_t>(flow.days));
}

Money maturityValue(Money principal, std::int64_t bps) {
    return principal.add(cumulativeLoanInterest(principal, bps, 30));
}

struct ExistingDebt { bool eligible = true; Money due{0}; };

ExistingDebt existingDebt(const std::vector<LoanRecord>& contracts, ActorId borrower, std::uint64_t day) {
    ExistingDebt result;
    for (const auto& loan : contracts) {
        if (loan.borrower != borrower || loan.state == LoanState::Repaid) continue;
        if (loan.state == LoanState::WrittenOff || loan.state == LoanState::Overdue ||
            (day > loan.due_day && (loan.principal.value() || loan.accrued_interest.value()))) {
            return {false, Money(0)};
        }
        if (loan.due_day > day && loan.due_day - day > 30) continue;
        const auto final_interest = cumulativeLoanInterest(loan.original_principal, loan.rate_basis_points, 30);
        result.due = result.due.add(loan.principal).add(final_interest.subtract(loan.interest_repaid));
    }
    return result;
}

Money maximumPrincipal(Money max_principal, Money repayment_limit, std::int64_t bps) {
    std::int64_t lower = 0;
    auto upper = std::min(max_principal.value(), repayment_limit.value());
    while (lower < upper) {
        const auto distance = upper - lower;
        const auto guess = lower + distance / 2 + distance % 2;
        bool fits = false;
        try {
            fits = maturityValue(Money(guess), bps).value() <= repayment_limit.value();
        } catch (const std::overflow_error&) {
            // A contractual amount above INT64_MAX always exceeds a Money cap.
        }
        if (fits) lower = guess;
        else upper = guess - 1;
    }
    return Money(lower);
}

} // namespace

WorkSelection chooseEmployment(ActorId worker, Quantity capacity, const std::vector<JobAvailability>& offers,
                               IncomeTaxState tax, std::int64_t tax_bps, std::optional<ActorId> previous_employer,
                               std::int64_t loyalty_bps, std::size_t search_limit) {
    if (tax_bps < 0 || tax_bps > 10000 || loyalty_bps < 0 || loyalty_bps > 10000 || !search_limit) {
        throw std::invalid_argument("invalid job selection limits");
    }
    if (!capacity.value()) return {WorkPlanStatus::NoCapacity, {}};
    if (offers.empty()) return {WorkPlanStatus::NoOffer, {}};
    std::optional<ScoredJob> best, previous;
    std::size_t remaining_search = search_limit;
    bool had_funded_slot = false;
    for (const auto& row : offers) {
        const auto& offer = row.offer;
        if (!offer.gross_wage.value() || row.funded_slots.value() > offer.slots.value()) {
            throw std::invalid_argument("invalid funded job offer");
        }
        const auto tax_capacity = (std::numeric_limits<std::int64_t>::max() - tax.income.value()) / offer.gross_wage.value();
        const auto limit = std::min({capacity.value(), row.funded_slots.value(), tax_capacity});
        if (static_cast<std::uint64_t>(limit) > remaining_search) return {WorkPlanStatus::SearchLimit, {}};
        remaining_search -= static_cast<std::size_t>(limit);
        had_funded_slot |= row.funded_slots.value() > 0;
        for (std::int64_t j = 0; j < limit; ++j) {
            const Quantity quantity(j + 1);
            const auto net = splitIncomeTax(tax.income, tax.tax,
                offer.gross_wage.multiply(quantity.value()), tax_bps).net;
            if (!net.value()) continue;
            const ScoredJob choice{AcceptJobAction{offer.id, worker, quantity}, offer.employer, net};
            if (!best || preferred(choice, *best)) best = choice;
            if (previous_employer == offer.employer && (!previous || preferred(choice, *previous))) previous = choice;
        }
    }
    if (!best) return {had_funded_slot ? WorkPlanStatus::NoTakeHome : WorkPlanStatus::PayrollShort, {}};
    if (previous && unitRate(*previous, *best, static_cast<std::uint32_t>(10000 - loyalty_bps)) >= 0) {
        best = previous;
    }
    return {WorkPlanStatus::Ready, best->action, best->net};
}

DecisionRequest makeEmploymentRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, TraitRange job_loyalty_bps, std::size_t search_limit) {
    const auto& worker = registry.actor(draft.actor);
    if (worker.kind != ActorKind::Person || !worker.personality || draft.time.phase != 3) {
        throw std::invalid_argument("employment request requires a phase 3 person");
    }
    const auto frozen_capacity = ledger.laborCapacity(worker.id, draft.time.day);
    if (!frozen_capacity) throw std::invalid_argument("employment requires frozen capacity for this worker and day");
    draft.parameters.life_capacity = *frozen_capacity;
    const auto observation = buildObservation(registry, ledger, draft.actor, draft.time, draft.parameters);
    std::vector<JobAvailability> jobs;
    for (const auto& job : observation.jobs) {
        const auto cash = ledger.balance(registry.accountFor(job.employer).id);
        jobs.push_back({job, Quantity(std::min(job.slots.value(), cash.value() / job.gross_wage.value()))});
    }
    const auto capacity = ledger.remainingCapacity(worker.id);
    const auto loyalty = traitCoefficient(job_loyalty_bps.minimum, job_loyalty_bps.maximum,
                                          worker.personality->get(Trait::JobLoyalty));
    const auto selection = chooseEmployment(worker.id, capacity, jobs, ledger.incomeTax(worker.id),
        ledger.taxBasisPoints(), observation.history.last_employer, loyalty, search_limit);
    const auto reason = [&] {
        switch (selection.status) {
            case WorkPlanStatus::Ready: return "skip-job";
            case WorkPlanStatus::NoCapacity: return "no-capacity";
            case WorkPlanStatus::NoOffer: return "no-job";
            case WorkPlanStatus::PayrollShort: return "payroll-short";
            case WorkPlanStatus::NoTakeHome: return "no-take-home";
            case WorkPlanStatus::SearchLimit: return "search-limit";
        }
        throw std::logic_error("unknown job selection status");
    };
    draft.candidates = {{"pass", PassAction{reason()}}};
    if (selection.action) {
        draft.candidates.push_back({"take-job", *selection.action,
            {{"take_home", SignedInteger(selection.take_home.value())}}});
    }
    return makeDecisionRequest(registry, ledger, std::move(draft));
}

std::optional<PostJobAction> planPosting(ActorId employer, Quantity remaining_plan, Quantity configured_slots,
                                         Money wage_per_slot, Money wage_budget, Money cash, std::string role) {
    if (!wage_per_slot.value() || !validDecisionId(role)) throw std::invalid_argument("invalid posting parameters");
    const auto funded = std::min(wage_budget.value(), cash.value()) / wage_per_slot.value();
    const auto slots = std::min({funded, remaining_plan.value(), configured_slots.value()});
    if (slots == 0) return {};
    return PostJobAction{employer, wage_per_slot, Quantity(1), Quantity(slots), std::move(role)};
}

std::optional<CapitalContributionAction> planContribution(ActorId owner, ActorId business, Money cash,
    Money food_cost, Money business_gap, TraitRange household_reserve, const Personality& personality) {
    const auto reserve = traitCoefficient(household_reserve.minimum, household_reserve.maximum,
                                         personality.get(Trait::CashCaution));
    if (reserve < 0) throw std::invalid_argument("negative household reserve");
    const auto available = std::max<std::int64_t>(0, cash.value() - food_cost.value());
    const auto amount = std::min(business_gap.value(), std::max<std::int64_t>(0, available - reserve));
    if (!amount) return {};
    return CapitalContributionAction{owner, business, Money(amount)};
}

BorrowPlan planBorrowing(ActorId borrower, std::uint64_t day, const Observation& observation, Money required_cash,
    Money expected_take_home, RecurringNetFlow flow, const BorrowingLimits& limits, const Personality& personality) {
    if (day == 0 || limits.lender_limit_bps < 0 || limits.lender_limit_bps > 10000 ||
        limits.borrower_limit_bps.minimum < 0 || limits.borrower_limit_bps.maximum > 10000) {
        throw std::invalid_argument("invalid loan policy limits");
    }
    const auto cash_gap = std::max<std::int64_t>(0, required_cash.value() - observation.self.cash.value());
    const Money gap(std::max<std::int64_t>(0, cash_gap - expected_take_home.value()));
    if (!gap.value()) return {BorrowPlanStatus::NoGap, gap, Money(0), {}};
    if (!observation.constraints.eligible_for_loan) return {BorrowPlanStatus::Ineligible, gap, Money(0), {}};
    const auto existing = existingDebt(observation.self.contracts, borrower, day);
    if (!existing.eligible) return {BorrowPlanStatus::Ineligible, gap, existing.due, {}};
    if (observation.loan_offers.empty()) return {BorrowPlanStatus::NoOffer, gap, existing.due, {}};

    const auto tolerance = traitCoefficient(limits.borrower_limit_bps.minimum, limits.borrower_limit_bps.maximum,
                                            personality.get(Trait::DebtTolerance));
    const auto capacity = dailySurplus(flow).multiply(30).value();
    const auto borrower_capacity = checkedScaleDown(std::max<std::int64_t>(0, capacity - existing.due.value()),
                                                     tolerance, 10000);
    const auto lender_capacity = std::max<std::int64_t>(0,
        checkedScaleDown(capacity, limits.lender_limit_bps, 10000) - existing.due.value());
    const Money max_repayment(std::min(borrower_capacity, lender_capacity));
    struct Proposal { RequestLoanAction action; Money maturity; ActorId lender; };
    std::vector<Proposal> proposals;
    for (const auto& offer : observation.loan_offers) {
        if (offer.day != day) continue;
        const Money cap(std::min({gap.value(), limits.maximum_principal.value(), offer.maximum.value()}));
        const auto principal = maximumPrincipal(cap, max_repayment, offer.bps);
        if (!principal.value()) continue;
        const auto addProposal = [&](Money amount) {
            proposals.push_back({RequestLoanAction{offer.id, borrower, amount, observation.objective.purpose},
                                 maturityValue(amount, offer.bps), offer.lender});
        };
        addProposal(principal);
        if (principal.value() > 1) addProposal(Money(principal.value() / 2));
    }
    std::sort(proposals.begin(), proposals.end(), [](const auto& a, const auto& b) {
        return std::make_tuple(-a.action.principal.value(), a.maturity.value(), a.lender, a.action.offer) <
               std::make_tuple(-b.action.principal.value(), b.maturity.value(), b.lender, b.action.offer);
    });
    BorrowPlan plan{proposals.empty() ? BorrowPlanStatus::NoRepaymentCapacity : BorrowPlanStatus::Ready,
                    gap, existing.due, {}};
    for (auto& proposal : proposals) plan.candidates.push_back(std::move(proposal.action));
    return plan;
}

DecisionRequest makeBorrowingRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, Money required_cash, Money expected_take_home,
    RecurringNetFlow flow, const BorrowingLimits& limits) {
    const auto& actor = registry.actor(draft.actor);
    const auto controller = actor.kind == ActorKind::Person ? std::optional<ActorId>(actor.id) : actor.owner_person_id;
    if (draft.time.phase != 2 || !controller ||
        (actor.kind != ActorKind::Person && actor.kind != ActorKind::Business)) {
        throw std::invalid_argument("borrowing needs a person or owned business during funding");
    }
    const auto& person = registry.actor(*controller);
    if (!person.personality) throw std::invalid_argument("loan borrower controller has no personality");
    const auto observation = buildObservation(registry, ledger, draft.actor, draft.time, draft.parameters);
    if (flow.days != observation.history.observations) {
        throw std::invalid_argument("loan forecast must use the committed history window");
    }
    const auto plan = planBorrowing(actor.id, draft.time.day, observation, required_cash,
        actor.kind == ActorKind::Person ? expected_take_home : Money(0), flow, limits, *person.personality);
    const auto reason = [&] {
        switch (plan.status) {
            case BorrowPlanStatus::Ready: return "skip-loan";
            case BorrowPlanStatus::NoGap: return "no-funding-gap";
            case BorrowPlanStatus::Ineligible: return "borrower-ineligible";
            case BorrowPlanStatus::NoOffer: return "no-loan-offer";
            case BorrowPlanStatus::NoRepaymentCapacity: return "no-repayment-capacity";
        }
        throw std::logic_error("unknown borrowing status");
    };
    draft.candidates = {{"pass", PassAction{reason()}}};
    for (const auto& action : plan.candidates) {
        draft.candidates.push_back({"loan-" + std::to_string(draft.candidates.size()), action});
    }
    return makeDecisionRequest(registry, ledger, std::move(draft));
}

std::optional<DistributeAction> planDistribution(ActorId owner, Money cash, Money settlement_limit,
    Money frozen_reserve, Money tomorrow_cost, TraitRange additional_reserve, const Personality& personality) {
    const auto additional = traitCoefficient(additional_reserve.minimum, additional_reserve.maximum,
                                            personality.get(Trait::CashCaution));
    if (additional < 0) throw std::invalid_argument("negative operating reserve");
    const auto reserve = std::max(frozen_reserve.value(), checkedAdd(tomorrow_cost.value(), additional));
    const auto available = std::max<std::int64_t>(0, cash.value() - reserve);
    const auto gross = std::min(available, settlement_limit.value());
    if (!gross) return {};
    return DistributeAction{owner, Money(gross), Money(reserve)};
}

} // namespace economy
