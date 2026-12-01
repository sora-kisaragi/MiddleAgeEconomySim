#include "core/settlement_service.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
#include <limits>
using namespace economy;
namespace {
class FiscalLedgerTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({{"p","p",ActorKind::Person},{"q","q",ActorKind::Person},
        {"b","b",ActorKind::Business,"p",true},{"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}});
    ActorId p=registry.actorByKey("p").id,q=registry.actorByKey("q").id,b=registry.actorByKey("b").id,
        g=registry.actorByKey("g").id,l=registry.actorByKey("l").id;
    std::uint64_t seq=0,day=1;
    AccountId account(ActorId actor) {return registry.accountFor(actor).id;}
    std::map<AccountId,Money> cash(std::int64_t government=100) {return {{account(b),Money(1000)},{account(g),Money(government)},{account(l),Money(1000)}};}
    void start(SettlementService& s) {
        auto id=++seq;
        ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::Advance,{}}).status,SettlementStatus::Succeeded);
        id=++seq;
        ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::SetCapacity,{{p,Quantity(100)},{q,Quantity(100)}}}).status,SettlementStatus::Succeeded);
    }
    EmploymentCommand wage(SettlementService& s,std::int64_t gross,unsigned phase=3) {
        auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,phase,id),b,p,p,Quantity(1),Money(gross)};
    }
    GovernmentBudgetCommand budget(SettlementService& s,std::int64_t cap,std::vector<SpendingRequest> plan) {
        auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},Money(cap),std::move(plan)};
    }
    GovernmentSpendCommand spend(SettlementService& s) {
        auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,2,id),g,{}};
    }
    IncomePaymentCommand dividend(SettlementService& s,std::int64_t gross) {
        auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,11,id),b,p,p,Money(gross)};
    }
};
}
TEST_F(FiscalLedgerTest, SplitAndCombinedIncomeHaveSameTaxIncludingZeroTaxUpdatesAndReplay) {
    SettlementService split(registry,cash(),{}, {},FiscalSetup{3333});start(split);
    for(int i=0;i<3;++i) {
        auto c=wage(split,3);ASSERT_EQ(split.execute(c).status,SettlementStatus::Succeeded);
        ASSERT_EQ(split.execute(c).status,SettlementStatus::Succeeded);
    }
    EXPECT_EQ(split.incomeTax(p).income,Money(9));EXPECT_EQ(split.incomeTax(p).tax,Money(2));
    ASSERT_EQ(split.incomeHistory().size(),3U);EXPECT_EQ(split.incomeHistory()[0].tax,Money(0));
    EXPECT_EQ(split.incomeHistory()[0].cumulative_income,Money(3));
    EXPECT_EQ(split.balance(account(p)),Money(7));EXPECT_EQ(split.balance(account(g)),Money(102));
    SettlementService whole(registry,cash(),{}, {},FiscalSetup{3333});seq=0;start(whole);
    ASSERT_EQ(whole.execute(wage(whole,9)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(whole.incomeTax(p).tax,split.incomeTax(p).tax);EXPECT_EQ(whole.totalCash(),Money(2100));
}
TEST_F(FiscalLedgerTest, WageAndDistributionShareLifetimeRemainderAcrossDayBoundary) {
    GoodsSetup setup;setup.products={ProductId(1)};setup.balances.emplace(std::make_pair(b,ProductId(1)),Quantity(1));
    auto opening=cash();opening.emplace(account(q),Money(9));
    SettlementService s(registry,opening,{},setup,FiscalSetup{1000});start(s);
    ASSERT_EQ(s.execute(wage(s,6)).status,SettlementStatus::Succeeded);
    const auto quote=s.publishQuote(b,ProductId(1),Money(9),1,1,TradeChannel::Retail,registry.storeFor(b));
    auto id=++seq;ASSERT_EQ(s.execute(TradeCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),q,q,
        quote.id,quote.price_version,Quantity(1),Money(9),false}).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(dividend(s,3)).status,SettlementStatus::Succeeded);
    ++day;start(s);ASSERT_EQ(s.execute(wage(s,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.incomeTax(p).income,Money(10));EXPECT_EQ(s.incomeTax(p).tax,Money(1));
    EXPECT_EQ(s.incomeHistory()[1].kind,IncomeKind::ProfitDistribution);
    EXPECT_EQ(s.incomeHistory().back().net,Money(0));EXPECT_EQ(s.balance(account(p)),Money(9));
}
TEST_F(FiscalLedgerTest, TaxRateAndMaximumMoneyAreCheckedWithoutMultiplicationOverflow) {
    const Money max(std::numeric_limits<std::int64_t>::max());
    const auto split=splitIncomeTax(Money(0),Money(0),max,10000);
    EXPECT_EQ(split.tax,max);EXPECT_EQ(split.net,Money(0));
    EXPECT_EQ(splitIncomeTax(Money(0),Money(0),max,0).net,max);
    EXPECT_THROW(splitIncomeTax(max,Money(0),Money(1),0),std::overflow_error);
    EXPECT_THROW((SettlementService(registry,{}, {},{},FiscalSetup{10001})),std::invalid_argument);
    EXPECT_THROW((SettlementService(registry,{}, {},{},FiscalSetup{-1})),std::invalid_argument);
}
TEST_F(FiscalLedgerTest, LoanCapitalAndDebtWriteoffNeverBecomeTaxableIncome) {
    SettlementService s(registry,cash(),{}, {},FiscalSetup{1000});start(s);
    auto id=++seq;const auto loan=s.execute(LoanOriginationCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),l,{},p,Money(100),0,0});
    ASSERT_EQ(loan.status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(CapitalCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),p,p,b,Money(100)}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(LoanRepaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(31,10,id),p,p}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.incomeTax(p).income,Money(0));EXPECT_TRUE(s.incomeHistory().empty());EXPECT_EQ(s.totalCash(),Money(2100));
}
TEST_F(FiscalLedgerTest, BudgetPriorityPartialSupportAndUnmetAmountsAreRecorded) {
    SettlementService s(registry,cash(10),{}, {},FiscalSetup{1000});start(s);
    auto c=budget(s,8,{{b,SpendingKind::BusinessSubsidy,Money(8),99},
        {p,SpendingKind::PublicWage,Money(3),99},{q,SpendingKind::LifeSupport,Money(6),0}});
    ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    const auto pay=spend(s);ASSERT_EQ(s.execute(pay).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(pay).status,SettlementStatus::Succeeded);
    auto rows=s.spendingHistory();ASSERT_EQ(rows.size(),3U);
    EXPECT_EQ(rows[0].kind,SpendingKind::LifeSupport);EXPECT_EQ(rows[0].paid,Money(6));
    EXPECT_EQ(rows[1].paid,Money(0));EXPECT_EQ(rows[1].unmet,Money(3)); // whole wage unit cannot fit
    EXPECT_EQ(rows[2].paid,Money(2));EXPECT_EQ(rows[2].unmet,Money(6));
    EXPECT_TRUE(s.laborSlots().empty());EXPECT_TRUE(s.incomeHistory().empty());
    EXPECT_EQ(s.governmentBudget(1)->spent,Money(8));EXPECT_EQ(s.balance(account(g)),Money(2));
    EXPECT_EQ(s.totalCash(),Money(2010));
}
TEST_F(FiscalLedgerTest, PublicWageIsGrossBudgetExpenseAndTaxCannotReplenishSameDayBudget) {
    SettlementService s(registry,cash(10),{}, {},FiscalSetup{1000});start(s);
    ASSERT_EQ(s.execute(budget(s,10,{{p,SpendingKind::PublicWage,Money(10),0},{b,SpendingKind::BusinessSubsidy,Money(5),0}})).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.balance(account(p)),Money(9));EXPECT_EQ(s.balance(account(g)),Money(1));
    EXPECT_EQ(s.governmentBudget(1)->spent,Money(10));EXPECT_EQ(s.spendingHistory()[1].paid,Money(0));
    EXPECT_EQ(s.availableLabor(g),Quantity(1));EXPECT_EQ(s.remainingCapacity(p),Quantity(99));
    EXPECT_EQ(s.laborSlots()[0].paid_wage,Money(10));EXPECT_EQ(s.incomeTax(p).tax,Money(1));
}
TEST_F(FiscalLedgerTest, LateTaxIncomeCannotIncreaseOpeningBudgetEvenIfFreezeIsDelayed) {
    SettlementService s(registry,cash(0),{}, {},FiscalSetup{1000});start(s);
    ASSERT_EQ(s.execute(wage(s,100,1)).status,SettlementStatus::Succeeded); // test trusted-boundary ordering
    ASSERT_EQ(s.execute(budget(s,100,{{q,SpendingKind::LifeSupport,Money(20),0}})).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.governmentBudget(1)->opening_cash,Money(0));EXPECT_EQ(s.governmentBudget(1)->limit,Money(0));
    EXPECT_EQ(s.spendingHistory()[0].paid,Money(0));EXPECT_EQ(s.spendingHistory()[0].unmet,Money(20));
    EXPECT_EQ(s.balance(account(g)),Money(10));
}
TEST_F(FiscalLedgerTest, NeedThenDailyRotationDeterminesSameCategoryPriority) {
    SettlementService s(registry,cash(9),{}, {},FiscalSetup{0});start(s);
    ASSERT_EQ(s.execute(budget(s,3,{{q,SpendingKind::LifeSupport,Money(3),1},{p,SpendingKind::LifeSupport,Money(3),1}})).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.spendingHistory()[0].recipient,std::min(p,q));
    ++day;start(s);
    ASSERT_EQ(s.execute(budget(s,3,{{p,SpendingKind::LifeSupport,Money(3),1},{q,SpendingKind::LifeSupport,Money(3),1},{b,SpendingKind::BusinessSubsidy,Money(3),1}})).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.spendingHistory()[2].recipient,std::max(p,q));
    ++day;start(s);
    ASSERT_EQ(s.execute(budget(s,3,{{p,SpendingKind::LifeSupport,Money(3),0},{q,SpendingKind::LifeSupport,Money(3),2}})).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);EXPECT_EQ(s.spendingHistory()[5].recipient,q);
}
TEST_F(FiscalLedgerTest, GovernmentRawTransfersAndUnbudgetedPayrollCannotBypassCeiling) {
    SettlementService s(registry,cash(),{}, {},FiscalSetup{1000});start(s);
    auto id=++seq;EXPECT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,2,id),g,{},account(g),{{account(p),Money(1)}}}).reason,SettlementReason::Unauthorized);
    auto c=wage(s,1);c.actor_id=g;c.controller_person_id={};EXPECT_EQ(s.execute(c).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.balance(account(g)),Money(100));EXPECT_TRUE(s.laborSlots().empty());
}
TEST_F(FiscalLedgerTest, FrozenPlanCannotResetBudgetAndInvalidPlansLeaveNoSnapshot) {
    SettlementService s(registry,cash(),{}, {},FiscalSetup{0});start(s);
    EXPECT_EQ(s.execute(budget(s,10,{{b,SpendingKind::LifeSupport,Money(1),0}})).reason,SettlementReason::Unauthorized);
    EXPECT_FALSE(s.governmentBudget(1));
    EXPECT_EQ(s.execute(budget(s,10,{{p,SpendingKind::LifeSupport,Money(1),0},{p,SpendingKind::LifeSupport,Money(1),0}})).reason,SettlementReason::InvalidRequest);
    ASSERT_EQ(s.execute(budget(s,10,{})).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(budget(s,100,{})).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.governmentBudget(1)->limit,Money(10));
}
TEST_F(FiscalLedgerTest, PayrollFailuresPublishNeitherTaxBaseCashLaborNorHistory) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        seq=0;bool fail=false;
        SettlementService s(registry,cash(),[&](SettlementStage at){if(fail&&stage==at)throw std::bad_alloc();},{},FiscalSetup{1000});
        start(s);auto c=wage(s,100);const auto version=s.stateVersion(),count=s.processedCount();
        fail=true;EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.incomeTax(p).income,Money(0));EXPECT_TRUE(s.incomeHistory().empty());EXPECT_TRUE(s.laborSlots().empty());
        EXPECT_EQ(s.balance(account(g)),Money(100));EXPECT_EQ(s.balance(account(b)),Money(1000));
        EXPECT_EQ(s.stateVersion(),version);EXPECT_EQ(s.processedCount(),count);
        fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
}
TEST_F(FiscalLedgerTest, GovernmentPlanFailuresDoNotPublishEarlierPaymentsOrBudgetConsumption) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        seq=0;bool fail=false;
        SettlementService s(registry,cash(),[&](SettlementStage at){if(fail&&stage==at)throw std::bad_alloc();},{},FiscalSetup{1000});
        start(s);ASSERT_EQ(s.execute(budget(s,100,{{q,SpendingKind::LifeSupport,Money(5),0},{p,SpendingKind::PublicWage,Money(10),0}})).status,SettlementStatus::Succeeded);
        auto c=spend(s);fail=true;EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.governmentBudget(1)->spent,Money(0));EXPECT_FALSE(s.governmentBudget(1)->executed);
        EXPECT_TRUE(s.spendingHistory().empty());EXPECT_TRUE(s.incomeHistory().empty());EXPECT_TRUE(s.laborSlots().empty());
        EXPECT_EQ(s.balance(account(g)),Money(100));EXPECT_EQ(s.balance(account(q)),Money(0));
        fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
}
TEST_F(FiscalLedgerTest, DistributionRejectsNonOwnerInsufficientFundsAndWrongPhase) {
    SettlementService s(registry,cash(),{}, {},FiscalSetup{1000});start(s);
    auto c=dividend(s,1);c.recipient=q;EXPECT_EQ(s.execute(c).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.execute(dividend(s,1001)).reason,SettlementReason::DistributionLimit);
    EXPECT_TRUE(s.incomeHistory().empty());EXPECT_EQ(s.incomeTax(p).income,Money(0));
}
TEST(FiscalDailyTest, ActualDayUsesIncomeNotBalanceTaxAndCarriesBudgetUnmetRecords) {
    std::vector<Person> people(1);people[0].money=100;people[0].daily_income=20;
    std::vector<Business> businesses(1);businesses[0].money=100;businesses[0].product="小麦";businesses[0].price=5;businesses[0].daily_production=1;
    Government government;government.money=0;government.daily_budget=50;
    LoanProvider lender;Market market;std::vector<TradeRoute> routes;
    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
    const auto runtime=people[0].runtime_goods;
    EXPECT_EQ(runtime->incomeTax(*people[0].id).income,Money(20));EXPECT_EQ(runtime->incomeTax(*people[0].id).tax,Money(2));
    EXPECT_EQ(people[0].cash(),113);EXPECT_EQ(government.cash(),2);
    EXPECT_EQ(runtime->governmentBudget()->limit,Money(0));EXPECT_EQ(runtime->totalCash(),200);
    government.spending_requests={{*people[0].id,SpendingKind::LifeSupport,Money(5),1}};
    ASSERT_TRUE(simulateDay(people,businesses,market,government,lender,routes));
    EXPECT_EQ(runtime->governmentBudget()->opening_cash,Money(2));EXPECT_EQ(runtime->governmentBudget()->spent,Money(2));
    EXPECT_EQ(runtime->spendingHistory().back().paid,Money(2));EXPECT_EQ(runtime->spendingHistory().back().unmet,Money(3));
    EXPECT_EQ(runtime->incomeTax(*people[0].id).income,Money(40));EXPECT_EQ(runtime->incomeTax(*people[0].id).tax,Money(4));
    EXPECT_EQ(runtime->totalCash(),200);
}
TEST_F(FiscalLedgerTest, MaximumSalaryAndLifetimeIncomeOverflowPreserveAtomicity) {
    const Money max(std::numeric_limits<std::int64_t>::max());
    SettlementService taxed(registry,{{account(b),max}},{},{},FiscalSetup{10000});start(taxed);
    ASSERT_EQ(taxed.execute(wage(taxed,max.value())).status,SettlementStatus::Succeeded);
    EXPECT_EQ(taxed.balance(account(g)),max);EXPECT_EQ(taxed.balance(account(p)),Money(0));
    EXPECT_EQ(taxed.incomeTax(p).tax,max);EXPECT_EQ(taxed.totalCash(),max);
    seq=0;SettlementService untaxed(registry,{{account(b),max}},{},{},FiscalSetup{0});start(untaxed);
    ASSERT_EQ(untaxed.execute(wage(untaxed,max.value())).status,SettlementStatus::Succeeded);
    auto id=++seq;
    ASSERT_EQ(untaxed.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),untaxed.stateVersion(),GameTime(day,3,id),p,p,account(p),{{account(l),max}}}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(untaxed.execute(LoanOriginationCommand{CommandId(id),std::string(64,'a'),untaxed.stateVersion(),GameTime(day,3,id),l,{},b,Money(1),0}).status,SettlementStatus::Succeeded);
    const auto version=untaxed.stateVersion();
    EXPECT_EQ(untaxed.execute(wage(untaxed,1)).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(untaxed.balance(account(b)),Money(1));EXPECT_EQ(untaxed.stateVersion(),version);
    EXPECT_EQ(untaxed.incomeHistory().size(),1U);EXPECT_EQ(untaxed.laborSlots()[0].granted,Quantity(1));
}
TEST_F(FiscalLedgerTest, ClosingBusinessAfterBudgetFreezeRecordsUnmetWithoutPaying) {
    SettlementService s(registry,cash(),{},{},FiscalSetup{1000});start(s);
    ASSERT_EQ(s.execute(budget(s,100,{{b,SpendingKind::BusinessSubsidy,Money(10),0}})).status,SettlementStatus::Succeeded);
    registry.closeBusiness(b);
    ASSERT_EQ(s.execute(spend(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.spendingHistory()[0].unmet,Money(10));EXPECT_EQ(s.spendingHistory()[0].paid,Money(0));
    EXPECT_EQ(s.governmentBudget(1)->spent,Money(0));EXPECT_EQ(s.balance(account(g)),Money(100));
}
