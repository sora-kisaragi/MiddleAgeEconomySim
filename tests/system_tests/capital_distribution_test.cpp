#include "core/settlement_service.h"
#include "../cash_fixture.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
using namespace economy;
namespace {
class CapitalDistributionTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({{"p","p",ActorKind::Person},{"h","h",ActorKind::Person},
        {"b","b",ActorKind::Business,"p",true},{"s","s",ActorKind::Business,"h"},
        {"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}});
    ActorId p=registry.actorByKey("p").id,h=registry.actorByKey("h").id,b=registry.actorByKey("b").id,
        seller=registry.actorByKey("s").id,g=registry.actorByKey("g").id,l=registry.actorByKey("l").id;
    ProductId item{1},input{2};std::uint64_t seq=0,day=1;
    AccountId account(ActorId actor){return registry.accountFor(actor).id;}
    GoodsSetup goods() {GoodsSetup s;s.products={item,input};s.balances.emplace(std::make_pair(b,item),Quantity(10));s.balances.emplace(std::make_pair(seller,input),Quantity(1));return s;}
    std::map<AccountId,Money> cash(std::int64_t business=0){return {{account(p),Money(100)},{account(h),Money(100)},{account(l),Money(1000)},{account(b),Money(business)}};}
    CapitalCommand capital(SettlementService& s,std::int64_t amount,ActorId owner) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),owner,owner,b,Money(amount)};}
    IncomePaymentCommand distribution(SettlementService& s,std::int64_t amount) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,11,id),b,p,p,Money(amount)};}
    void sellProfit(SettlementService& s,std::int64_t price=5) {
        const auto quote=s.publishQuote(b,item,Money(price),day,1,TradeChannel::Retail,registry.storeFor(b));auto id=++seq;
        ASSERT_EQ(s.execute(TradeCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),h,h,
            quote.id,quote.price_version,Quantity(10),Money(price*10),false}).status,SettlementStatus::Succeeded);
    }
    BusinessFinanceCommand finance(SettlementService& s,std::int64_t reserve) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),b,p,Money(reserve)};}
    LoanOriginationCommand loan(SettlementService& s,std::int64_t rate=0) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),l,{},b,Money(100),rate};}
};
}
TEST_F(CapitalDistributionTest, OwnerContributionIsExplicitAtomicNonIncomeAndIncreasesPaidInCapitalOnce) {
    auto setup=goods();setup.book_values.emplace(std::make_pair(b,item),Money(4));SettlementService s(registry,cash(5),{},setup,FiscalSetup{1000});
    auto c=capital(s,30,p);ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.paidInCapital(b),Money(39));EXPECT_EQ(s.balance(account(p)),Money(70));EXPECT_EQ(s.balance(account(b)),Money(35));
    EXPECT_EQ(s.accounting(b).profit,0);EXPECT_EQ(s.accounting(b).sales,Money(0));EXPECT_EQ(s.accounting(b).operating_cash_flow,0);
    auto returned=capital(s,30,p);returned.actor_id=b;returned.controller_person_id=p;returned.action=CapitalAction::Return;
    EXPECT_EQ(s.execute(returned).reason,SettlementReason::CapitalReturnDisabled);EXPECT_EQ(s.paidInCapital(b),Money(39));
    EXPECT_EQ(s.netCashFlow(b),30);EXPECT_EQ(s.incomeTax(p).income,Money(0));EXPECT_EQ(s.capitalHistory().size(),1U);EXPECT_EQ(s.totalCash(),Money(1205));
}
TEST_F(CapitalDistributionTest, ForeignOwnerInsufficientFundsAndCapitalReturnNeverMoveCash) {
    SettlementService s(registry,cash(),{},goods());
    EXPECT_EQ(s.execute(capital(s,10,h)).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.execute(capital(s,101,p)).reason,SettlementReason::InsufficientFunds);
    auto returned=capital(s,10,p);returned.action=CapitalAction::Return;EXPECT_EQ(s.execute(returned).reason,SettlementReason::CapitalReturnDisabled);
    EXPECT_EQ(s.balance(account(p)),Money(100));EXPECT_EQ(s.balance(account(b)),Money(0));EXPECT_TRUE(s.capitalHistory().empty());
}
TEST_F(CapitalDistributionTest, GeneralCashAndHouseholdBusinessGoodsCrossingsCannotBypassCommands) {
    SettlementService s(registry,cash(10),{},goods());
    auto id=++seq;EXPECT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),b,p,account(b),{{account(p),Money(1)}}}).reason,SettlementReason::Unauthorized);
    id=++seq;EXPECT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),p,p,account(p),{{account(b),Money(1)}}}).reason,SettlementReason::Unauthorized);
    id=++seq;EXPECT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),l,{},account(l),{{account(p),Money(1)}}}).reason,SettlementReason::Unauthorized);
    id=++seq;EXPECT_EQ(s.execute(GoodsFlowCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),b,p,GoodsFlowKind::Transfer,item,Quantity(1),p}).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.balance(account(b)),Money(10));EXPECT_EQ(s.goodsBalance(b,item),Quantity(10));EXPECT_EQ(s.totalCash(),Money(1210));
}
TEST_F(CapitalDistributionTest, DistributionHonorsCashReserveProfitTaxAndOneSuccessPerDay) {
    auto setup=goods();setup.working_reserves.emplace(b,Money(50));SettlementService s(registry,cash(10),{},setup,FiscalSetup{1000});
    sellProfit(s);EXPECT_EQ(s.distributionLimit(b,day),Money(10));
    EXPECT_EQ(s.execute(distribution(s,11)).reason,SettlementReason::DistributionLimit);
    auto c=distribution(s,10);ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.balance(account(b)),Money(50));EXPECT_EQ(s.balance(account(p)),Money(109));EXPECT_EQ(s.balance(account(g)),Money(1));
    EXPECT_EQ(s.accounting(b).profit,50);EXPECT_EQ(s.accounting(b).undistributedProfit(),40);EXPECT_EQ(s.incomeTax(p).income,Money(10));
    EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::DistributionAlreadyDone);EXPECT_EQ(s.distributionLimit(b,day),Money(0));EXPECT_EQ(s.incomeHistory().size(),1U);
    ++day;ASSERT_EQ(s.execute(finance(s,40)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(distribution(s,10)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(b).undistributedProfit(),30);EXPECT_EQ(s.incomeTax(p).income,Money(20));
}
TEST_F(CapitalDistributionTest, ContributionAndBorrowingDoNotIncreaseDistributableProfit) {
    SettlementService s(registry,cash(),{},goods());ASSERT_EQ(s.execute(capital(s,30,p)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(loan(s)).status,SettlementStatus::Succeeded);EXPECT_EQ(s.balance(account(b)),Money(130));
    EXPECT_EQ(s.distributionLimit(b,day),Money(0));EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::DistributionLimit);
    EXPECT_EQ(s.paidInCapital(b),Money(30));EXPECT_EQ(s.accounting(b).profit,0);EXPECT_EQ(s.incomeTax(p).income,Money(0));
}
TEST_F(CapitalDistributionTest, PositiveProfitWithoutCurrentCashCannotBeDistributed) {
    SettlementService s(registry,cash(),{},goods());sellProfit(s);
    const auto quote=s.publishQuote(seller,input,Money(50),day,1,TradeChannel::Wholesale,{});auto id=++seq;
    ASSERT_EQ(s.execute(TradeCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),b,p,
        quote.id,quote.price_version,Quantity(1),Money(50),false}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(b).profit,50);EXPECT_EQ(s.balance(account(b)),Money(0));
    EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::DistributionLimit);
}
TEST_F(CapitalDistributionTest, OutstandingDueDebtBlocksUntilFullRepaymentThenDistributionSucceeds) {
    SettlementService s(registry,cash(),{},goods(),FiscalSetup{1000});ASSERT_EQ(s.execute(loan(s)).status,SettlementStatus::Succeeded);sellProfit(s);
    day=31;EXPECT_EQ(s.execute(distribution(s,10)).reason,SettlementReason::OutstandingDueDebt);EXPECT_EQ(s.distributionLimit(b,day),Money(0));
    auto id=++seq;ASSERT_EQ(s.execute(LoanRepaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,10,id),b,p}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.distributionLimit(b,day),Money(50));ASSERT_EQ(s.execute(distribution(s,50)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.incomeTax(p).income,Money(50));EXPECT_EQ(s.incomeTax(p).tax,Money(5));EXPECT_EQ(s.accounting(b).undistributedProfit(),0);
}
TEST_F(CapitalDistributionTest, UnpostedCurrentInterestIsDeductedBeforeLimitAndAccruedWithDistribution) {
    SettlementService s(registry,cash(),{},goods());ASSERT_EQ(s.execute(loan(s,500)).status,SettlementStatus::Succeeded);sellProfit(s);
    day=10;EXPECT_EQ(s.distributionLimit(b,day),Money(49));
    EXPECT_EQ(s.execute(distribution(s,50)).reason,SettlementReason::DistributionLimit);
    ASSERT_EQ(s.execute(distribution(s,49)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(b).interest_expense,Money(1));EXPECT_EQ(s.accounting(b).profit,49);EXPECT_EQ(s.accounting(b).undistributedProfit(),0);
}
TEST_F(CapitalDistributionTest, ReserveCannotBeChangedTwiceSameDayAndPersistsIfNextDayPlanOmitted) {
    SettlementService s(registry,cash(),{},goods());ASSERT_EQ(s.execute(finance(s,40)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(finance(s,40)).status,SettlementStatus::Succeeded);EXPECT_EQ(s.execute(finance(s,0)).reason,SettlementReason::InvalidRequest);
    sellProfit(s);EXPECT_EQ(s.distributionLimit(b,day),Money(10));++day;EXPECT_EQ(s.distributionLimit(b,day),Money(10));
    ASSERT_EQ(s.execute(finance(s,30)).status,SettlementStatus::Succeeded);EXPECT_EQ(s.distributionLimit(b,day),Money(20));
}
TEST_F(CapitalDistributionTest, ClosingBusinessNeverReturnsAssetsOrCapitalToHousehold) {
    auto setup=goods();setup.book_values.emplace(std::make_pair(b,item),Money(4));SettlementService s(registry,cash(5),{},setup);
    const auto capital_before=s.paidInCapital(b);registry.closeBusiness(b);
    EXPECT_EQ(s.balance(account(b)),Money(5));EXPECT_EQ(s.goodsBalance(b,item),Quantity(10));EXPECT_EQ(s.inventoryBookValue(b,item),Money(4));EXPECT_EQ(s.paidInCapital(b),capital_before);
    EXPECT_EQ(s.balance(account(p)),Money(100));EXPECT_EQ(s.distributionLimit(b,day),Money(0));EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::InactiveActor);
}
TEST_F(CapitalDistributionTest, MaximumPaidCapitalOverflowRejectsBothCounterAndCash) {
    auto setup=goods();setup.book_values.emplace(std::make_pair(b,item),Money(std::numeric_limits<std::int64_t>::max()));
    SettlementService s(registry,cash(),{},setup);EXPECT_EQ(s.execute(capital(s,1,p)).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(s.balance(account(p)),Money(100));EXPECT_EQ(s.balance(account(b)),Money(0));EXPECT_TRUE(s.capitalHistory().empty());
}
TEST_F(CapitalDistributionTest, ContributionFailuresNeverPublishCounterCashHistoryOrResult) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::AfterAccounting,SettlementStage::BeforePublish}) {
        seq=0;bool fail=true;SettlementService s(registry,cash(),[&](SettlementStage at){if(fail&&at==stage)throw std::bad_alloc();},goods());
        auto c=capital(s,30,p);EXPECT_THROW(s.execute(c),std::bad_alloc);EXPECT_EQ(s.balance(account(p)),Money(100));EXPECT_EQ(s.paidInCapital(b),Money(0));
        EXPECT_TRUE(s.capitalHistory().empty());EXPECT_EQ(s.processedCount(),0U);fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
}
TEST_F(CapitalDistributionTest, DistributionFailuresNeverConsumeDailyRightOrPublishTaxAccountingOrCash) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::AfterAccounting,SettlementStage::BeforePublish}) {
        seq=0;bool fail=false;SettlementService s(registry,cash(),[&](SettlementStage at){if(fail&&at==stage)throw std::bad_alloc();},goods(),FiscalSetup{1000});
        sellProfit(s);auto c=distribution(s,10);auto count=s.processedCount();fail=true;EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.distributionLimit(b,day),Money(50));EXPECT_EQ(s.accounting(b).distributions,Money(0));EXPECT_EQ(s.balance(account(p)),Money(100));
        EXPECT_EQ(s.balance(account(g)),Money(0));EXPECT_TRUE(s.incomeHistory().empty());EXPECT_EQ(s.processedCount(),count);
        fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
}
TEST(CapitalRuntimeTest, GenericTransferCannotStandInForExplicitOwnerContributionOrBailOutBusiness) {
    Person owner;owner.money=100;Business b;Government g;LoanProvider l;auto runtime=bindCash({&owner,&b,&g,&l});
    EXPECT_FALSE(owner.transferMoneyTo(&b,20));EXPECT_FALSE(owner.provideService(&b,"work",10));EXPECT_EQ(owner.cash(),100);EXPECT_EQ(b.cash(),0);
    ASSERT_TRUE(owner.contributeCapital(&b,20));EXPECT_EQ(owner.cash(),80);EXPECT_EQ(b.cash(),20);EXPECT_EQ(runtime->paidInCapital(*b.id),Money(20));
    EXPECT_FALSE(b.transferMoneyTo(&owner,1));EXPECT_FALSE(b.distributeProfit(1));EXPECT_EQ(runtime->totalCash(),100);
}
TEST_F(CapitalDistributionTest, ProfitLimitStillBindsWhenBorrowedCashExceedsIt) {
    SettlementService s(registry,cash(),{},goods());ASSERT_EQ(s.execute(loan(s)).status,SettlementStatus::Succeeded);sellProfit(s);
    EXPECT_EQ(s.balance(account(b)),Money(150));EXPECT_EQ(s.distributionLimit(b,day),Money(50));
    EXPECT_EQ(s.execute(distribution(s,51)).reason,SettlementReason::DistributionLimit);
    EXPECT_EQ(s.accounting(b).undistributedProfit(),50);EXPECT_EQ(s.balance(account(p)),Money(100));
}
TEST_F(CapitalDistributionTest, LossCarryForwardCannotBeDistributedEvenWithCashAvailable) {
    SettlementService s(registry,cash(100),{},goods());auto id=++seq;
    ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::Advance,{}}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::SetCapacity,{{p,Quantity(1)}}}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(EmploymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,3,id),b,p,p,Quantity(1),Money(60)}).status,SettlementStatus::Succeeded);
    sellProfit(s);EXPECT_EQ(s.accounting(b).profit,-10);EXPECT_EQ(s.balance(account(b)),Money(90));
    EXPECT_EQ(s.distributionLimit(b,day),Money(0));EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::DistributionLimit);
}
TEST_F(CapitalDistributionTest, PartialRepaymentLeavesDistributionBlockedWithoutOwnerGuarantee) {
    SettlementService s(registry,cash(),{},goods());ASSERT_EQ(s.execute(loan(s)).status,SettlementStatus::Succeeded);sellProfit(s);
    const auto quote=s.publishQuote(seller,input,Money(130),day,1,TradeChannel::Wholesale,{});auto id=++seq;
    ASSERT_EQ(s.execute(TradeCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),b,p,
        quote.id,quote.price_version,Quantity(1),Money(130),false}).status,SettlementStatus::Succeeded);
    day=31;id=++seq;ASSERT_EQ(s.execute(LoanRepaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,10,id),b,p}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).principal,Money(80));EXPECT_EQ(s.balance(account(p)),Money(100));
    EXPECT_EQ(s.execute(distribution(s,1)).reason,SettlementReason::OutstandingDueDebt);EXPECT_EQ(s.accounting(b).profit,50);
}
TEST_F(CapitalDistributionTest, InstitutionalGoodsCustodyCannotRelayBusinessAssetsToHouseholds) {
    auto setup=goods();setup.balances.emplace(std::make_pair(l,item),Quantity(1));setup.balances.emplace(std::make_pair(g,item),Quantity(1));
    SettlementService s(registry,cash(),{},setup);
    for(auto institution:{l,g}) {
        auto id=++seq;EXPECT_EQ(s.execute(GoodsFlowCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),b,p,
            GoodsFlowKind::Transfer,item,Quantity(1),institution}).reason,SettlementReason::Unauthorized);
        id=++seq;EXPECT_EQ(s.execute(GoodsFlowCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),institution,{},
            GoodsFlowKind::Transfer,item,Quantity(1),p}).reason,SettlementReason::Unauthorized);
        EXPECT_EQ(s.goodsBalance(institution,item),Quantity(1));
    }
    EXPECT_EQ(s.goodsBalance(b,item),Quantity(10));EXPECT_EQ(s.goodsBalance(p,item),Quantity(0));
    EXPECT_TRUE(s.goodsHistory().empty());EXPECT_TRUE(s.costHistory().empty());EXPECT_TRUE(s.incomeHistory().empty());
}
TEST(CapitalDailyTest, OmittedNextDayReserveRetainsExplicitPreviousDayPlan) {
    std::vector<Person> people(1);people[0].money=100;
    std::vector<Business> businesses(1);auto& b=businesses[0];b.money=100;b.product="小麦";b.price=5;b.daily_production=1;b.working_capital_reserve=50;
    Government government;LoanProvider lender;Market market;std::vector<TradeRoute> routes;
    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));auto runtime=people[0].runtime_goods;
    EXPECT_EQ(runtime->workingReserve(*b.id),Money(50));b.working_capital_reserve.reset();
    ASSERT_TRUE(simulateDay(people,businesses,market,government,lender,routes));
    EXPECT_EQ(runtime->workingReserve(*b.id),Money(50));EXPECT_EQ(runtime->totalCash(),200);
}
