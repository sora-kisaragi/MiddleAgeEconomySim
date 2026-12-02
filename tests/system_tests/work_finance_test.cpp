#include "decision/decision_execution.h"
#include "decision/work_finance.h"

#include <gtest/gtest.h>
#include <limits>

using namespace economy;

namespace {

Personality profile(std::uint16_t caution, std::uint16_t debt) {
    return Personality({0, caution, debt, 0, 0, 0, 0});
}

TEST(WorkFinanceRulesTest, ComparesExactNetRatesAndLoyaltyWithoutPreRounding) {
    const ActorId worker(1), former(2), competitor(3);
    const std::vector<JobAvailability> jobs{
        {{JobOfferId(1), former, Money(11), Quantity(3), "farm", 1, 1}, Quantity(3)},
        {{JobOfferId(2), competitor, Money(12), Quantity(3), "mill", 1, 1}, Quantity(3)}};
    const auto pick = [&](std::uint16_t trait) {
        const Personality personality({0, 0, 0, trait, 0, 0, 0});
        const auto loyalty = traitCoefficient(0, 10000, personality.get(Trait::JobLoyalty));
        return chooseEmployment(worker, Quantity(3), jobs, {}, 1000, former, loyalty, 6);
    };
    ASSERT_TRUE(pick(0).action);
    EXPECT_EQ(pick(0).action->offer, JobOfferId(2));
    EXPECT_EQ(pick(909).action->offer, JobOfferId(2));
    EXPECT_EQ(pick(910).action->offer, JobOfferId(1));
    EXPECT_EQ(pick(910).take_home, Money(30));
    EXPECT_EQ(chooseEmployment(worker, Quantity(3), jobs, {}, 1000, former, 0, 5).status, WorkPlanStatus::SearchLimit);
    EXPECT_EQ(chooseEmployment(worker, Quantity(0), jobs, {}, 1000, former, 0, 6).status, WorkPlanStatus::NoCapacity);
    auto unfunded = jobs;
    for (auto& row : unfunded) row.funded_slots = Quantity(0);
    EXPECT_EQ(chooseEmployment(worker, Quantity(1), unfunded, {}, 1000, {}, 0, 5).status, WorkPlanStatus::PayrollShort);
    EXPECT_EQ(chooseEmployment(worker, Quantity(1), jobs, {}, 10000, {}, 0, 5).status, WorkPlanStatus::NoTakeHome);

    const auto large = std::numeric_limits<std::int64_t>::max() / 2;
    const std::vector<JobAvailability> large_jobs{
        {{JobOfferId(1), former, Money(large - 1), Quantity(2), "farm", 1, 1}, Quantity(2)},
        {{JobOfferId(2), competitor, Money(large), Quantity(2), "mill", 1, 1}, Quantity(2)}};
    const auto exact = chooseEmployment(worker, Quantity(2), large_jobs, {}, 0, {}, 0, 4);
    ASSERT_TRUE(exact.action);
    EXPECT_EQ(exact.action->offer, JobOfferId(2));
    EXPECT_EQ(exact.action->labor, Quantity(2));
    EXPECT_EQ(exact.take_home, Money(large * 2));
}

TEST(WorkFinanceRulesTest, BoundsContributionAndDistributionByCashAndReserve) {
    const ActorId owner(1), business(2);
    const auto offer = planPosting(business, Quantity(5), Quantity(4), Money(7), Money(20), Money(29), "fields");
    ASSERT_TRUE(offer);
    EXPECT_EQ(offer->slots, Quantity(2));
    EXPECT_EQ(offer->labor_per_slot, Quantity(1));
    EXPECT_FALSE(planPosting(business, Quantity(5), Quantity(4), Money(7), Money(20), Money(6), "fields"));

    const auto low = planContribution(owner, business, Money(30), Money(12), Money(15), {0, 20}, profile(0, 0));
    ASSERT_TRUE(low);
    EXPECT_EQ(low->amount, Money(15));
    EXPECT_FALSE(planContribution(owner, business, Money(30), Money(12), Money(15), {0, 20}, profile(10000, 0)));

    const auto payout = [&](std::uint16_t caution) {
        return planDistribution(owner, Money(50), Money(30), Money(5), Money(22), {0, 15}, profile(caution, 0));
    };
    ASSERT_TRUE(payout(0));
    ASSERT_TRUE(payout(10000));
    EXPECT_EQ(payout(0)->gross, Money(28));
    EXPECT_EQ(payout(10000)->gross, Money(13));
    EXPECT_EQ(payout(10000)->reserve, Money(37));
    EXPECT_FALSE(planDistribution(owner, Money(50), Money(0), Money(5), Money(22), {0, 15}, profile(0, 0)));
}

TEST(WorkFinanceRulesTest, UsesMaturityInterestAndBothBorrowingCaps) {
    const ActorId borrower(1), lender(2);
    Observation observation;
    observation.self.cash = Money(10);
    observation.objective.purpose = "working-capital";
    observation.constraints.eligible_for_loan = true;
    observation.loan_offers.push_back({LoanOfferId(1), lender, Money(40), 1000, 9, 1});
    const BorrowingLimits limits{Money(50), {0, 10000}, 8000};
    const auto plan = [&](std::uint16_t debt) {
        return planBorrowing(borrower, 9, observation, Money(100), Money(5),
            {Money(7), Money(2), 1, Money(900)}, limits, profile(0, debt));
    };
    ASSERT_EQ(plan(0).status, BorrowPlanStatus::NoRepaymentCapacity);
    EXPECT_EQ(plan(10000).gap, Money(85));
    ASSERT_EQ(plan(10000).candidates.size(), 2u);
    EXPECT_EQ(plan(10000).candidates.front().principal, Money(40));
    observation.self.contracts.push_back({LoanId(1), lender, borrower, Money(100), Money(60), Money(2),
        1000, 2, 32, 9, LoanState::Active, 7, Money(2), Money(40), Money(2)});
    EXPECT_EQ(plan(10000).existing_due, Money(68));
    EXPECT_EQ(plan(10000).candidates.front().principal, Money(40));
    EXPECT_EQ(plan(5000).candidates.front().principal, Money(38));
    observation.self.contracts.front().state = LoanState::WrittenOff;
    EXPECT_EQ(plan(10000).status, BorrowPlanStatus::Ineligible);
    EXPECT_EQ(observation.self.cash, Money(10));
}

TEST(WorkFinanceRulesTest, PreparesRealPayrollAndPreservesCommonRejection) {
    const auto actors = ActorRegistry::fromSpecs({
        {"owner", "店主", ActorKind::Person}, {"worker", "職人", ActorKind::Person},
        {"shop", "工房", ActorKind::Business, "owner"},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    const auto owner = actors.actorByKey("owner").id;
    const auto worker = actors.actorByKey("worker").id;
    const auto shop = actors.actorByKey("shop").id;
    const auto gov = actors.institution(ActorKind::Government);
    GoodsSetup setup;
    setup.worker_capacity.emplace(worker, Quantity(2));
    SettlementService ledger(actors, {{actors.accountFor(shop).id, Money(12)}}, {}, setup, FiscalSetup{1000});
    ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(1), std::string(64, 'a'), 0, GameTime(1, 1, 1), gov, {},
        LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
    ObservationParameters input;
    input.purpose = "employment";
    input.life_capacity = Quantity(99);
    input.public_jobs = {{JobOfferId(1), shop, Money(12), Quantity(2), "fields", 1, 1}};
    const auto request = makeEmploymentRequest(actors, ledger,
        {"run", "d1.p3.worker.r1", worker, GameTime(1, 3, 2), "job",
         {std::string(64, 'a'), "traits.v1", "jobs.v1", "rule.v1"}, input, {}}, {0, 0}, 8);
    ASSERT_EQ(request.details()->observation.self.labor_capacity, Quantity(2));
    ASSERT_EQ(request.candidates().size(), 2u);
    const auto dispatch = DecisionInvocation(request, "run").receive(actors, ledger, "run",
        {"decision.v1", request.decisionId(), request.inputHash(), "take-job", ReasonCode::WorkIncome}, {});
    ASSERT_EQ(dispatch.receipt.status, ReceiptStatus::Prepared);
    const auto accept = std::get<AcceptJobAction>(dispatch.selected.action);
    EXPECT_EQ(accept.labor, Quantity(1));
    const auto accepted = ledger.execute(EmploymentCommand{CommandId(2), request.inputHash(), ledger.stateVersion(),
        GameTime(1, 3, 2), shop, owner, worker, accept.labor, Money(12)});
    ASSERT_EQ(accepted.status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.balance(actors.accountFor(worker).id), Money(11));
    EXPECT_EQ(ledger.incomeTax(worker).tax, Money(1));
    EXPECT_EQ(ledger.remainingCapacity(worker), Quantity(1));
    const auto failed = ledger.execute(EmploymentCommand{CommandId(3), request.inputHash(), ledger.stateVersion(),
        GameTime(1, 3, 3), shop, owner, worker, accept.labor, Money(12)});
    EXPECT_EQ(failed.reason, SettlementReason::InsufficientFunds);
    EXPECT_EQ(ledger.remainingCapacity(worker), Quantity(1));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST(WorkFinanceRulesTest, SendsCapitalLoanAndProtectedDistributionThroughCommonLedger) {
    const auto actors = ActorRegistry::fromSpecs({
        {"owner", "事業主", ActorKind::Person}, {"shopper", "商人", ActorKind::Person},
        {"farm", "農場", ActorKind::Business, "owner"},
        {"store", "店舗", ActorKind::Business, "shopper", true},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    const auto owner = actors.actorByKey("owner").id;
    const auto farm = actors.actorByKey("farm").id;
    const auto store = actors.actorByKey("store").id;
    const auto lender = actors.institution(ActorKind::Lender);
    const ProductId wheat(1);
    GoodsSetup setup;
    setup.products.insert(wheat);
    setup.balances.emplace(std::make_pair(farm, wheat), Quantity(2));
    setup.working_reserves.emplace(farm, Money(5));
    SettlementService ledger(actors, {{actors.accountFor(owner).id, Money(40)}, {actors.accountFor(farm).id, Money(10)},
        {actors.accountFor(store).id, Money(100)}, {actors.accountFor(lender).id, Money(50)}}, {}, setup);

    auto select = [&](ActorId actor, GameTime time, ObservationParameters parameters, Action action) {
        const auto request = makeDecisionRequest(actors, ledger, {"run", "decision-" + std::to_string(time.sequence_in_day),
            actor, time, "finance", {std::string(64, 'a'), "traits.v1", "finance.v1", "rule.v1"}, parameters,
            {{"pass", PassAction{"no-finance-action"}}, {"finance", std::move(action)}}});
        return DecisionInvocation(request, "run").receive(actors, ledger, "run",
            {"decision.v1", request.decisionId(), request.inputHash(), "finance", ReasonCode::FinanceGap},
            [&] { return CommandId(time.sequence_in_day); });
    };
    ObservationParameters input;
    input.purpose = "working-capital";
    const auto capital = planContribution(owner, farm, Money(40), Money(20), Money(10), {0, 5}, profile(10000, 0));
    ASSERT_TRUE(capital);
    ASSERT_EQ(select(owner, GameTime(1, 2, 1), input, *capital).receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.paidInCapital(farm), Money(20));

    input.constraints.eligible_for_loan = true;
    input.public_loans = {{LoanOfferId(1), lender, Money(100), 0, 1, 1}};
    const auto time = GameTime(1, 2, 2);
    const auto observed = buildObservation(actors, ledger, farm, time, input);
    ASSERT_EQ(observed.loan_offers.front().maximum, Money(50));
    const auto borrowing = planBorrowing(farm, 1, observed, Money(60), Money(0),
        {Money(0), Money(0), 0, Money(2)}, {Money(50), {0, 10000}, 10000}, profile(0, 10000));
    ASSERT_EQ(borrowing.status, BorrowPlanStatus::Ready);
    ASSERT_EQ(borrowing.candidates.front().principal, Money(40));
    auto loan_draft = DecisionDraft{"run", "decision-loan", farm, time, "finance",
        {std::string(64, 'a'), "traits.v1", "finance.v1", "rule.v1"}, input, {}};
    const auto limits = BorrowingLimits{Money(50), {10000, 10000}, 10000};
    const auto unable = makeBorrowingRequest(actors, ledger, loan_draft, Money(60), Money(0),
        {Money(0), Money(0), 0, Money(0)}, limits);
    ASSERT_EQ(unable.candidates().size(), 1u);
    EXPECT_THROW(DecisionInvocation(unable, "run").receive(actors, ledger, "run",
        {"decision.v1", unable.decisionId(), unable.inputHash(), "loan-1", ReasonCode::FinanceGap},
        [] { return CommandId(2); }), std::invalid_argument);
    EXPECT_FALSE(ledger.result(CommandId(2)));
    const auto funded = makeBorrowingRequest(actors, ledger, loan_draft, Money(60), Money(0),
        {Money(0), Money(0), 0, Money(2)}, limits);
    const auto borrowed = DecisionInvocation(funded, "run").receive(actors, ledger, "run",
        {"decision.v1", funded.decisionId(), funded.inputHash(), "loan-1", ReasonCode::FinanceGap},
        [] { return CommandId(2); });
    ASSERT_EQ(borrowed.receipt.status, ReceiptStatus::Applied);
    ASSERT_TRUE(borrowed.settlement->loan_id);
    EXPECT_EQ(ledger.loan(*borrowed.settlement->loan_id).principal, Money(40));

    const auto quote = ledger.publishQuote(farm, wheat, Money(20), 1, 1, TradeChannel::Wholesale);
    ASSERT_EQ(ledger.execute(TradeCommand{CommandId(3), std::string(64, 'b'), ledger.stateVersion(),
        GameTime(1, 7, 3), store, actors.actorByKey("shopper").id, quote.id, 1, Quantity(2), Money(40)}).status,
        SettlementStatus::Succeeded);
    const auto payout = planDistribution(owner, ledger.balance(actors.accountFor(farm).id), ledger.distributionLimit(farm, 1),
        ledger.workingReserve(farm), Money(75), {0, 10}, profile(10000, 0));
    ASSERT_TRUE(payout);
    EXPECT_EQ(payout->gross, Money(15));
    EXPECT_THROW(select(farm, GameTime(1, 11, 4), input, DistributeAction{owner, Money(16), Money(85)}),
                 std::invalid_argument);
    ASSERT_EQ(select(farm, GameTime(1, 11, 4), input, *payout).receipt.status, ReceiptStatus::Applied);
    EXPECT_EQ(ledger.balance(actors.accountFor(farm).id), Money(85));
    EXPECT_TRUE(ledger.auditConservation());
}

} // namespace
