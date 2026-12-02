#include "circulation/employment.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace economy::circulation {

EmploymentTarget employmentTarget(const ValidatedSettings& settings, const BusinessPlan& plan, Quantity owner_work) {
    const auto& producer = settings.values().producers.at(plan.business);
    if (plan.recipe != producer.recipe || plan.jobs.value() > producer.max_slots ||
        owner_work.value() > plan.jobs.value() ||
        plan.budget.wages.value() != checkedMultiply(plan.jobs.value(), producer.wage_per_slot)) {
        throw std::invalid_argument("employment target and business plan do not match");
    }
    return {plan.jobs, owner_work, Quantity(producer.max_slots), Money(producer.wage_per_slot), plan.budget.wages};
}

} // namespace economy::circulation

using namespace economy;
using namespace economy::circulation;

namespace {

DecisionDraft employmentDraft(const EmploymentPlan& plan, ActorId actor, GameTime time,
                              std::string slot, ObservationParameters parameters) {
    const auto id = "d" + std::to_string(time.day) + ".p3.a" + std::to_string(actor.value()) +
        "." + slot + ".r" + std::to_string(time.sequence_in_day);
    return {plan.run_id, id, actor, time, std::move(slot),
        {plan.config_hash, "traits.v1", "employment.v1", "work-finance.v1"}, std::move(parameters), {}};
}

DecisionResponse select(const DecisionRequest& request, ReasonCode reason) {
    const auto& choice = request.candidates().back();
    return {"decision.v1", request.decisionId(), request.inputHash(), choice.id,
        std::holds_alternative<PassAction>(choice.action) ? ReasonCode::NoAction : reason};
}

} // namespace

void RuntimeGoods::completePublicWork() {
    const auto gov = registry_.institution(ActorKind::Government);
    if (!service_.availableLabor(gov).value()) return;
    const auto result = service_.execute(LaborDayCommand{CommandId(++command_), std::string(64, 'a'),
        service_.stateVersion(), GameTime(day_, 2, ++sequence_), gov, {}, LaborDayAction::CompletePublicWork, {}});
    if (result.status != SettlementStatus::Succeeded) throw std::logic_error("public work cannot be completed");
}

void RuntimeGoods::validateEmploymentPlan(const EmploymentPlan& plan, std::uint64_t day,
    const std::map<ActorId, Quantity>& capacities) const {
    if (plan.day != day || !validDecisionId(plan.run_id) || !validHash(plan.config_hash) || !plan.search_limit ||
        plan.loyalty_bps.minimum < 0 || plan.loyalty_bps.maximum < plan.loyalty_bps.minimum ||
        plan.loyalty_bps.maximum > 10000) throw std::invalid_argument("invalid employment plan");
    for (const auto& [business, target] : plan.businesses) {
        validateActor(business, ActorKind::Business);
        if (target.available_owner_work.value() > target.needed.value() || !target.wage_per_slot.value()) {
            throw std::invalid_argument("invalid employment target");
        }
    }
    for (auto worker : plan.looking_for_work) {
        if (!capacities.count(worker)) throw std::invalid_argument("work seeker lacks today's labor capacity");
    }
    for (const auto& [worker, employers] : plan.allowed_employers) {
        if (!capacities.count(worker) || !plan.looking_for_work.count(worker) || employers.empty() ||
            std::any_of(employers.begin(), employers.end(), [&](ActorId employer) { return !plan.businesses.count(employer); })) {
            throw std::invalid_argument("employment restriction does not match today's people and companies");
        }
    }
}

std::map<ActorId, OpenJobs> RuntimeGoods::runEmploymentPhase(const EmploymentPlan& plan,
                                          const std::map<ActorId, Quantity>& capacities) {
    validateEmploymentPlan(plan, day_, capacities);
    for (const auto& [worker, capacity] : capacities) {
        if (!(service_.laborCapacity(worker, day_) == capacity)) {
            throw std::invalid_argument("employment plan capacity differs from the ledger");
        }
    }
    std::map<ActorId, OpenJobs> postings;
    std::map<JobOfferId, ObservedJobOffer> open;
    const auto nextTime = [&] { return GameTime(day_, 3, ++sequence_); };
    const auto already_allocated = service_.laborSlots();
    std::vector<ActorId> employers;
    for (const auto& [business, target] : plan.businesses) employers.push_back(business);
    for (const auto business : decisionOrder(3, std::move(employers))) {
        const auto& target = plan.businesses.at(business);
        const auto& actor = registry_.actor(business);
        Quantity allocated(0), owner_allocated(0), paid_slots(0);
        Money paid_wages(0);
        for (const auto& slot : already_allocated) {
            if (slot.day != day_ || slot.employer != business) continue;
            allocated = allocated.add(slot.granted);
            if (slot.worker == actor.owner_person_id) owner_allocated = owner_allocated.add(slot.granted);
            if (slot.paid_wage.value()) paid_slots = paid_slots.add(slot.granted);
            paid_wages = paid_wages.add(slot.paid_wage);
        }
        const auto unassigned = std::max<std::int64_t>(0, target.needed.value() - allocated.value());
        const auto owner_room = std::max<std::int64_t>(0, target.available_owner_work.value() - owner_allocated.value());
        const auto self_work = actor.owner_person_id && capacities.count(*actor.owner_person_id) ?
            std::min({owner_room, service_.remainingCapacity(*actor.owner_person_id).value(), unassigned}) : 0;
        if (self_work && !ownerWork(business, self_work, 3)) throw std::logic_error("planned owner work was rejected");
        const Quantity needed(unassigned - self_work);
        const Quantity remaining_slots(std::max<std::int64_t>(0, target.maximum_posted.value() - paid_slots.value()));
        const Money remaining_budget(std::max<std::int64_t>(0, target.wage_budget.value() - paid_wages.value()));
        auto posting = planPosting(business, needed, remaining_slots, target.wage_per_slot, remaining_budget,
                                   Money(cash(business)), "private-work");
        if (!posting) {
            postings.emplace(business, OpenJobs{Quantity(0), Quantity(0), needed});
            continue;
        }
        ObservationParameters parameters;
        parameters.purpose = "job-posting";
        auto draft = employmentDraft(plan, business, nextTime(), "job-posting", std::move(parameters));
        draft.candidates = {{"pass", PassAction{"skip-posting"}}, {"post-job", *posting}};
        const auto request = makeDecisionRequest(registry_, service_, std::move(draft));
        const auto chosen = choose(request, select(request, ReasonCode::ProductionTarget));
        if (chosen.receipt.status != ReceiptStatus::Prepared) throw std::logic_error("job posting was not prepared");
        const auto& a = std::get<PostJobAction>(chosen.selected.action);
        postings.emplace(business, OpenJobs{a.slots, Quantity(0), needed.subtract(a.slots)});
        const JobOfferId id(business.value()); // one open posting per business within this dated phase
        open.emplace(id, ObservedJobOffer{id, business, a.gross_wage, a.slots, a.role, day_, 1});
    }
    std::vector<ActorId> workers;
    for (const auto& [worker, capacity] : capacities) workers.push_back(worker);
    if (drivesDecisions()) workers = decisionOrder(3, std::move(workers));
    else if (!workers.empty()) std::rotate(workers.begin(), workers.begin() + (day_ - 1) % workers.size(), workers.end());
    for (auto worker : workers) {
        if (!plan.looking_for_work.count(worker)) continue;
        std::set<JobOfferId> unavailable;
        while (service_.remainingCapacity(worker).value() && !open.empty()) {
            ObservationParameters parameters;
            parameters.purpose = "job-application";
            const auto acceptable = plan.allowed_employers.find(worker);
            for (const auto& [id, job] : open) {
                if (!unavailable.count(id) && registry_.actor(job.employer).owner_person_id != worker &&
                    (acceptable == plan.allowed_employers.end() || acceptable->second.count(job.employer))) {
                    parameters.public_jobs.push_back(job);
                }
            }
            const auto request = makeEmploymentRequest(registry_, service_,
                employmentDraft(plan, worker, nextTime(), "job-application", std::move(parameters)),
                plan.loyalty_bps, plan.search_limit);
            const auto chosen = choose(request, select(request, ReasonCode::WorkIncome));
            if (chosen.receipt.status == ReceiptStatus::Passed) break;
            const auto& a = std::get<AcceptJobAction>(chosen.selected.action);
            auto& offer = open.at(a.offer);
            const auto& business = registry_.actor(offer.employer);
            const auto hired = chosen.settlement ? *chosen.settlement :
                service_.execute(EmploymentCommand{CommandId(++command_), request.inputHash(), request.stateVersion(),
                    request.time(), business.id, business.owner_person_id, worker,
                    a.labor, offer.gross_wage.multiply(a.labor.value())});
            if (hired.status == SettlementStatus::Rejected) {
                if (hired.reason != SettlementReason::InsufficientFunds && hired.reason != SettlementReason::LaborCapacityExceeded) {
                    throw std::logic_error("prepared employment command was rejected");
                }
                unavailable.insert(a.offer);
                continue;
            }
            auto& result = postings.at(offer.employer);
            result.filled = result.filled.add(a.labor);
            offer.slots = offer.slots.subtract(a.labor);
            if (!offer.slots.value()) open.erase(a.offer);
            else ++offer.version;
        }
    }
    return postings;
}

EmploymentDay RuntimeGoods::summarizeEmployment(const EmploymentPlan& plan,
    const std::map<ActorId, Quantity>& capacities, const std::map<ActorId, OpenJobs>& postings) const {
    if (plan.day != day_) throw std::invalid_argument("employment report day mismatch");
    EmploymentDay report;
    std::map<ActorId, Quantity> assigned;
    for (const auto& [employer, posting] : postings) {
        auto& stats = report.employers[employer];
        stats.unfilled_jobs = posting.offered.subtract(posting.filled);
        stats.unfunded_jobs = posting.unfunded;
        report.unfilled_jobs = report.unfilled_jobs.add(stats.unfilled_jobs);
        report.unfunded_jobs = report.unfunded_jobs.add(stats.unfunded_jobs);
    }
    for (const auto& slot : service_.laborSlots()) {
        if (slot.day != day_) continue;
        if (slot.remaining.value() || !(slot.granted == slot.consumed.add(slot.expired))) {
            throw std::logic_error("employment report needs closed and balanced labor slots");
        }
        auto& stats = report.employers[slot.employer];
        stats.assigned = stats.assigned.add(slot.granted);
        stats.used = stats.used.add(slot.consumed);
        stats.expired = stats.expired.add(slot.expired);
        stats.gross_payroll = stats.gross_payroll.add(slot.paid_wage);
        if (slot.paid_wage.value()) report.idle_paid_labor = report.idle_paid_labor.add(slot.expired);
        auto worker = assigned.try_emplace(slot.worker, Quantity(0)).first;
        worker->second = worker->second.add(slot.granted);
    }
    for (const auto& [worker, capacity] : capacities) {
        const auto actual = assigned.try_emplace(worker, Quantity(0)).first->second;
        const auto unused = capacity.subtract(actual);
        const bool unemployed = capacity.value() > 0 && !actual.value() && plan.looking_for_work.count(worker);
        report.people.emplace(worker, WorkerDay{capacity, actual, unused, unemployed});
        report.unemployed += unemployed;
        report.unassigned = report.unassigned.add(unused);
    }
    if (assigned.size() != capacities.size()) throw std::logic_error("labor assigned to a worker outside today's capacity");
    return report;
}
