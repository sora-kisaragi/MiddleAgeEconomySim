#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "core/runtime_goods.h"
#include "system/simulation.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

struct PlannedVillage {
    std::shared_ptr<ActorRegistry> registry = std::make_shared<ActorRegistry>(ActorRegistry::fromSpecs({
        {"owner-a", "農場主", ActorKind::Person}, {"owner-b", "パン屋主", ActorKind::Person},
        {"worker-a", "作業員1", ActorKind::Person}, {"worker-b", "作業員2", ActorKind::Person},
        {"farm", "農場", ActorKind::Business, "owner-a", true},
        {"bakery", "パン屋", ActorKind::Business, "owner-b", true},
        {"lender", "金貸", ActorKind::Lender}, {"government", "政府", ActorKind::Government}}, 12));
    ActorId owner_a = id("owner-a"), owner_b = id("owner-b"), worker_a = id("worker-a"), worker_b = id("worker-b");
    ActorId farm = id("farm"), bakery = id("bakery"), lender_id = id("lender"), government_id = id("government");
    std::map<std::string, ProductId> products{{"小麦", ProductId(1)}, {"パン", ProductId(2)}};
    bool bootstrap_owner;
    std::shared_ptr<RuntimeGoods> ledger = std::make_shared<RuntimeGoods>(registry, openingGoods(), products,
        openingCash(), FiscalSetup{1000});
    std::vector<Person> people = std::vector<Person>(4);
    std::vector<Business> businesses = std::vector<Business>(2);
    Government government;
    LoanProvider lender;
    Market market;
    std::vector<TradeRoute> routes;

    explicit PlannedVillage(bool bootstrap = false) : bootstrap_owner(bootstrap) {
        const std::vector<ActorId> ids{owner_a, owner_b, worker_a, worker_b};
        for (std::size_t i = 0; i < people.size(); ++i) {
            people[i].id = ids[i];
            people[i].runtime_goods = ledger;
            people[i].labor_capacity = i == 2 ? 2 : 1;
        }
        businesses[0].id = farm;
        businesses[0].runtime_goods = ledger;
        businesses[0].product = "小麦";
        businesses[0].price = 10;
        businesses[0].daily_production = 2;
        businesses[1].id = bakery;
        businesses[1].runtime_goods = ledger;
        businesses[1].product = "パン";
        businesses[1].price = 20;
        businesses[1].daily_production = 0;
        government.id = government_id;
        government.runtime_goods = ledger;
        lender.id = lender_id;
        lender.runtime_goods = ledger;
        market.bindGoods(ledger);
        market.registerProduct("小麦", 10);
        market.registerProduct("パン", 20);
    }

    ActorId id(const std::string& key) const { return registry->actorByKey(key).id; }

    GoodsSetup openingGoods() const {
        GoodsSetup setup;
        setup.products = {products.at("小麦"), products.at("パン")};
        setup.food_units = {{products.at("小麦"), Quantity(1)}, {products.at("パン"), Quantity(2)}};
        setup.recipes.emplace("bread", ProcessingRecipe{{{products.at("小麦"), Quantity(2)}},
            {{products.at("パン"), Quantity(2)}}, Quantity(1)});
        if (bootstrap_owner) {
            setup.worker_capacity = {{owner_a, Quantity(1)}, {owner_b, Quantity(1)},
                {worker_a, Quantity(2)}, {worker_b, Quantity(1)}};
            setup.labor.emplace(farm, Quantity(1));
        }
        return setup;
    }

    std::map<AccountId, Money> openingCash() const {
        return {{registry->accountFor(owner_a).id, Money(50)}, {registry->accountFor(owner_b).id, Money(50)},
            {registry->accountFor(worker_a).id, Money(50)}, {registry->accountFor(worker_b).id, Money(50)},
            {registry->accountFor(farm).id, Money(12)}, {registry->accountFor(bakery).id, Money(10)},
            {registry->accountFor(government_id).id, Money(20)}};
    }

    bool run(EmploymentCycle& cycle) {
        ledger->beginDay(cycle.plan.day);
        if (!simulateDay(people, businesses, market, government, lender, routes, nullptr, &cycle)) return false;
        ledger->commitDay(cycle.plan.day);
        return true;
    }
};

TEST(PlannedEmploymentTest, DailyEntrySharesCapacityPaysBeforeProductionAndSeparatesUnusedLabor) {
    PlannedVillage v;
    v.government.spending_requests = {{v.worker_a, SpendingKind::PublicWage, Money(10), 0}};
    EmploymentCycle context{{1, "run", std::string(64, 'a'), {0, 0}, 200,
        {{v.farm, {Quantity(2), Quantity(1), Quantity(2), Money(12), Money(24)}},
         {v.bakery, {Quantity(2), Quantity(0), Quantity(2), Money(10), Money(20)}}},
        {v.owner_b, v.worker_a, v.worker_b}}, {}};
    ASSERT_TRUE(v.run(context));
    ASSERT_TRUE(context.finished);
    const auto& report = *context.finished;
    EXPECT_EQ(report.employers.at(v.government_id).used, Quantity(1));
    EXPECT_EQ(report.employers.at(v.government_id).gross_payroll, Money(10));
    EXPECT_EQ(report.employers.at(v.farm).assigned, Quantity(2));
    EXPECT_EQ(report.employers.at(v.farm).used, Quantity(1));
    EXPECT_EQ(report.employers.at(v.farm).expired, Quantity(1));
    EXPECT_EQ(report.employers.at(v.bakery).assigned, Quantity(1));
    EXPECT_EQ(report.employers.at(v.bakery).used, Quantity(0));
    EXPECT_EQ(report.employers.at(v.bakery).expired, Quantity(1));
    EXPECT_EQ(report.employers.at(v.bakery).unfunded_jobs, Quantity(1));
    EXPECT_EQ(report.employers.at(v.bakery).gross_payroll, Money(10));
    EXPECT_EQ(report.idle_paid_labor, Quantity(2));
    EXPECT_EQ(report.people.at(v.worker_a).assigned, Quantity(2));
    EXPECT_TRUE(report.people.at(v.worker_b).unemployed);
    EXPECT_EQ(report.unemployed, 1u);
    EXPECT_EQ(report.unassigned, Quantity(1));
    EXPECT_EQ(report.unfilled_jobs, Quantity(0));
    EXPECT_TRUE(v.ledger->audit());
    for (const auto& [id, worker] : report.people) EXPECT_EQ(worker.assigned.add(worker.unassigned), worker.capacity);
    for (const auto& [id, employer] : report.employers) EXPECT_EQ(employer.used.add(employer.expired), employer.assigned);
    const auto labor = v.ledger->laborHistory();
    EXPECT_TRUE(std::any_of(labor.begin(), labor.end(), [&](const LaborEntry& entry) {
        return entry.employer == v.government_id && entry.kind == LaborEntryKind::Consumed && entry.time.phase == 2;
    }));
    for (const auto& entry : v.ledger->incomeHistory()) {
        if (entry.kind == IncomeKind::Wage && entry.payer != v.government_id) EXPECT_EQ(entry.time.phase, 3);
    }
}

TEST(PlannedEmploymentTest, InsufficientPayrollCreatesNoWageOrSlotAndUnfilledJobsStaySeparate) {
    PlannedVillage v;
    EmploymentCycle context{{1, "run", std::string(64, 'a'), {0, 0}, 100,
        {{v.farm, {Quantity(1), Quantity(0), Quantity(1), Money(13), Money(13)}},
         {v.bakery, {Quantity(1), Quantity(0), Quantity(1), Money(10), Money(10)}}}, {}}, {}};
    ASSERT_TRUE(v.run(context));
    ASSERT_TRUE(context.finished);
    const auto& report = *context.finished;
    EXPECT_EQ(report.employers.at(v.farm).unfunded_jobs, Quantity(1));
    EXPECT_EQ(report.employers.at(v.bakery).unfilled_jobs, Quantity(1));
    EXPECT_EQ(report.employers.at(v.farm).assigned, Quantity(0));
    EXPECT_EQ(report.employers.at(v.bakery).assigned, Quantity(0));
    EXPECT_EQ(report.idle_paid_labor, Quantity(0));
    EXPECT_EQ(report.unemployed, 0u);
    EXPECT_TRUE(v.ledger->incomeHistory().empty());
    EXPECT_TRUE(v.ledger->laborSlots().empty());
}

TEST(PlannedEmploymentTest, ProductionPlanProjectionPreservesTheWageBudget) {
    const auto fixture = fourPersonFixture();
    const auto farm = fixture.registry.actorByKey("farm").id;
    const auto plan = planProduction(fixture.settings,
        PlanningFacts{farm, 1, 1, Money(100), Quantity(0), Quantity(2), {}, {}, {}, {}});
    ASSERT_GT(plan.jobs.value(), 0);
    const auto projected = employmentTarget(fixture.settings, plan, Quantity(1));
    EXPECT_EQ(projected.needed, plan.jobs);
    EXPECT_EQ(projected.wage_budget, plan.budget.wages);
    EXPECT_EQ(projected.available_owner_work, Quantity(1));
    EXPECT_EQ(projected.wage_per_slot.value(), fixture.settings.values().producers.at(farm).wage_per_slot);
}

TEST(PlannedEmploymentTest, MissingInputsDoNotRefundPrepaidWagesOrConsumeLabor) {
    PlannedVillage v;
    v.ledger->beginDay(1);
    v.ledger->beginDay();
    const std::map<ActorId, Quantity> capacity{{v.owner_a, Quantity(1)}, {v.owner_b, Quantity(1)},
        {v.worker_a, Quantity(2)}, {v.worker_b, Quantity(1)}};
    ASSERT_TRUE(v.ledger->startLaborDay(capacity));
    const EmploymentPlan plan{1, "run", std::string(64, 'a'), {0, 0}, 100,
        {{v.bakery, {Quantity(1), Quantity(0), Quantity(1), Money(10), Money(10)}}}, {v.worker_a}};
    const auto postings = v.ledger->runEmploymentPhase(plan, capacity);
    ASSERT_EQ(postings.at(v.bakery).filled, Quantity(1));
    ASSERT_EQ(v.ledger->cash(v.worker_a), 59);
    ASSERT_EQ(v.ledger->availableLabor(v.bakery), 1);
    ASSERT_FALSE(v.ledger->process(v.bakery, "bread", 1));
    EXPECT_EQ(v.ledger->cash(v.worker_a), 59);
    EXPECT_EQ(v.ledger->cash(v.bakery), 0);
    EXPECT_EQ(v.ledger->balance(v.bakery, "パン"), 0);
    EXPECT_EQ(v.ledger->availableLabor(v.bakery), 1);
    v.ledger->closeLaborDay();
    const auto report = v.ledger->summarizeEmployment(plan, capacity, postings);
    EXPECT_EQ(report.idle_paid_labor, Quantity(1));
    EXPECT_EQ(report.people.at(v.worker_a).unassigned, Quantity(1));
    EXPECT_FALSE(report.people.at(v.worker_a).unemployed);
    EXPECT_EQ(report.employers.at(v.bakery).expired, Quantity(1));
    EXPECT_EQ(v.ledger->incomeHistory().size(), 1u);
    EXPECT_TRUE(v.ledger->audit());
    v.ledger->commitDay(1);
}

TEST(PlannedEmploymentTest, OpeningOwnerWorkCountsAgainstTheBusinessPlan) {
    PlannedVillage v(true);
    EmploymentCycle context{{1, "run", std::string(64, 'a'), {0, 0}, 100,
        {{v.farm, {Quantity(1), Quantity(1), Quantity(1), Money(12), Money(12)}}}, {v.worker_a}}, {}};
    ASSERT_TRUE(v.run(context));
    ASSERT_TRUE(context.finished);
    const auto& farm = context.finished->employers.at(v.farm);
    EXPECT_EQ(farm.assigned, Quantity(1));
    EXPECT_EQ(farm.used, Quantity(1));
    EXPECT_EQ(farm.gross_payroll, Money(0));
    EXPECT_EQ(farm.unfilled_jobs, Quantity(0));
    const auto income = v.ledger->incomeHistory();
    EXPECT_TRUE(std::none_of(income.begin(), income.end(), [](const IncomeEntry& entry) {
        return entry.kind == IncomeKind::Wage;
    }));
    EXPECT_TRUE(context.finished->people.at(v.worker_a).unemployed);
}

TEST(PlannedEmploymentTest, ExistingPaidWorkKeepsItsWagesInsideTheOriginalBudget) {
    PlannedVillage v;
    v.ledger->beginDay(1);
    v.ledger->beginDay();
    const std::map<ActorId, Quantity> capacity{{v.owner_a, Quantity(1)}, {v.owner_b, Quantity(1)},
        {v.worker_a, Quantity(2)}, {v.worker_b, Quantity(1)}};
    ASSERT_TRUE(v.ledger->startLaborDay(capacity));
    ASSERT_TRUE(v.ledger->grantLabor(v.farm, v.worker_a, 1, 6, 3));
    const EmploymentPlan plan{1, "run", std::string(64, 'a'), {0, 0}, 100,
        {{v.farm, {Quantity(2), Quantity(0), Quantity(2), Money(6), Money(6)}}}, {v.worker_a, v.worker_b}};
    EXPECT_EQ(v.ledger->runEmploymentPhase(plan, capacity).at(v.farm).offered, Quantity(0));
    EXPECT_EQ(v.ledger->availableLabor(v.farm), 1);
    EXPECT_EQ(v.ledger->cash(v.farm), 6);
    EXPECT_EQ(v.ledger->incomeHistory().size(), 1u);
}

} // namespace
