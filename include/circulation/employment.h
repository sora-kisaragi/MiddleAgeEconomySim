#pragma once

#include "circulation/production_plan.h"
#include "decision/work_finance.h"

namespace economy::circulation {

struct EmploymentTarget {
    Quantity needed;
    Quantity available_owner_work;
    Quantity maximum_posted;
    Money wage_per_slot;
    Money wage_budget;
};

EmploymentTarget employmentTarget(const ValidatedSettings& settings, const BusinessPlan& plan,
                                  Quantity owner_work = Quantity(0));

struct EmploymentPlan {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    TraitRange loyalty_bps;
    std::size_t search_limit;
    std::map<ActorId, EmploymentTarget> businesses;
    std::set<ActorId> looking_for_work;
    std::map<ActorId, std::set<ActorId>> allowed_employers{};
};

struct OpenJobs {
    Quantity offered{0};
    Quantity filled{0};
    Quantity unfunded{0};
};

struct WorkerDay {
    Quantity capacity;
    Quantity assigned;
    Quantity unassigned;
    bool unemployed;
};

struct EmployerDay {
    Quantity assigned{0};
    Quantity used{0};
    Quantity expired{0};
    Quantity unfilled_jobs{0};
    Quantity unfunded_jobs{0};
    Money gross_payroll{0};
};

struct EmploymentDay {
    std::map<ActorId, WorkerDay> people;
    std::map<ActorId, EmployerDay> employers;
    std::size_t unemployed = 0;
    Quantity unassigned{0};
    Quantity unfilled_jobs{0};
    Quantity unfunded_jobs{0};
    Quantity idle_paid_labor{0};
};

struct EmploymentCycle {
    EmploymentPlan plan;
    std::optional<EmploymentDay> finished;
};

} // namespace economy::circulation
