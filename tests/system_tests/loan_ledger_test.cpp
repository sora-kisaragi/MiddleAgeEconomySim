#include "core/settlement_service.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
#include <limits>

using namespace economy;
namespace {
class LoanLedgerTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({
        {"person","person",ActorKind::Person},{"owner","owner",ActorKind::Person},
        {"business","business",ActorKind::Business,"owner"},
        {"lender","lender",ActorKind::Lender},{"government","government",ActorKind::Government}});
    ActorId lender=registry.actorByKey("lender").id;
    ActorId borrower=registry.actorByKey("person").id;
    ActorId business=registry.actorByKey("business").id;
    LoanOriginationCommand originate(std::uint64_t id,std::uint64_t version,ActorId to,
                                    std::int64_t amount=101,std::int64_t rate=500,std::uint64_t day=1) {
        return {CommandId(id),std::string(64,'a'),version,GameTime(day,6,id),lender,{},to,Money(amount),rate};
    }
    LoanAccrualCommand accrue(std::uint64_t id,std::uint64_t version,std::uint64_t day) {
        return {CommandId(id),std::string(64,'a'),version,GameTime(day,1,id),lender,{}};
    }
};
}

TEST_F(LoanLedgerTest, OriginationCreatesOneResolvableContractAndReplaysWithoutNewCashOrLoan) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    auto c=originate(1,0,borrower);
    const auto result=s.execute(c);
    ASSERT_EQ(result.status,SettlementStatus::Succeeded); ASSERT_TRUE(result.loan_id);
    EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(899));
    EXPECT_EQ(s.balance(registry.accountFor(borrower).id),Money(101));
    const auto loan=s.loan(*result.loan_id);
    EXPECT_EQ(registry.actor(loan.borrower).id,borrower); EXPECT_EQ(registry.actor(loan.lender).id,lender);
    EXPECT_EQ(loan.original_principal,Money(101)); EXPECT_EQ(loan.principal,Money(101));
    EXPECT_EQ(loan.accrued_interest,Money(0)); EXPECT_EQ(loan.start_day,1U); EXPECT_EQ(loan.due_day,31U);
    EXPECT_EQ(s.execute(c).loan_id,result.loan_id); EXPECT_EQ(s.loans().size(),1U);
    EXPECT_EQ(s.loanHistory().size(),1U); EXPECT_EQ(s.totalCash(),Money(1000));
    c.rate_basis_points=501;
    EXPECT_EQ(s.execute(c).reason,SettlementReason::IdConflict);
    EXPECT_EQ(s.loans().size(),1U);
}

TEST_F(LoanLedgerTest, EachDailyCumulativeDifferenceAddsToExactThirtyDayInterestWithNoCashCollection) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(101)}});
    ASSERT_EQ(s.execute(originate(1,0,borrower)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(0));
    for (std::uint64_t day=2;day<=31;++day) {
        const auto c=accrue(day,day-1,day);
        ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
        EXPECT_EQ(s.execute(c).version_after,day);
        EXPECT_EQ(s.loan(LoanId(1)).accrued_interest.value(),101*500*static_cast<std::int64_t>(day-1)/300000);
        EXPECT_EQ(s.balance(registry.accountFor(borrower).id),Money(101));
        EXPECT_EQ(s.totalCash(),Money(101));
    }
    const auto matured=s.loan(LoanId(1));
    EXPECT_EQ(matured.state,LoanState::Due); EXPECT_EQ(matured.accrued_interest,Money(5));
    std::int64_t sum=0;
    for (const auto& e:s.loanHistory()) if(e.kind==LoanEntryKind::InterestAccrued)sum+=e.interest_delta.value();
    EXPECT_EQ(sum,5);
    ASSERT_EQ(s.execute(accrue(32,31,100)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(5));
}

TEST_F(LoanLedgerTest, InsufficientFundsUnknownGovernmentAndClosedBorrowersNeverCreateOneSidedContracts) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(100)}});
    EXPECT_EQ(s.execute(originate(1,0,borrower)).reason,SettlementReason::InsufficientFunds);
    EXPECT_EQ(s.execute(originate(2,0,ActorId(999),50)).reason,SettlementReason::InvalidReference);
    EXPECT_EQ(s.execute(originate(3,0,registry.actorByKey("government").id,50)).reason,SettlementReason::Unauthorized);
    registry.closeBusiness(business);
    EXPECT_EQ(s.execute(originate(4,0,business,50)).reason,SettlementReason::InactiveActor);
    EXPECT_EQ(s.execute(originate(5,0,borrower,50,-1)).reason,SettlementReason::InvalidRequest);
    EXPECT_TRUE(s.loans().empty()); EXPECT_TRUE(s.loanHistory().empty());
    EXPECT_EQ(s.totalCash(),Money(100)); EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(100));
}

TEST_F(LoanLedgerTest, FailedPublicationPreservesCashContractsHistoryAndDeterministicNextLoanId) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool fail=true;
        SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}},
            [&](SettlementStage point){if(fail&&point==stage)throw std::bad_alloc();});
        auto c=originate(1,0,borrower);
        EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_TRUE(s.loans().empty()); EXPECT_TRUE(s.loanHistory().empty());
        EXPECT_EQ(s.processedCount(),0U); EXPECT_EQ(s.stateVersion(),0U);
        EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(1000));
        EXPECT_EQ(s.balance(registry.accountFor(borrower).id),Money(0));
        fail=false;
        ASSERT_EQ(s.execute(c).loan_id,LoanId(1));
    }
}

TEST_F(LoanLedgerTest, AccrualExceptionAndDuplicateSameDayNeverDuplicateInterestHistory) {
    bool fail=false;
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}},
        [&](SettlementStage point){if(fail&&point==SettlementStage::BeforePublish)throw std::bad_alloc();});
    ASSERT_EQ(s.execute(originate(1,0,borrower,1000)).status,SettlementStatus::Succeeded);
    const auto c=accrue(2,1,31);fail=true;
    EXPECT_THROW(s.execute(c),std::bad_alloc);
    EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(0)); EXPECT_EQ(s.loanHistory().size(),1U);
    fail=false;ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(50));
    EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    const LoanAccrualCommand again{CommandId(3),std::string(64,'a'),2,GameTime(31,1,3),lender,{}};
    EXPECT_EQ(s.execute(again).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loanHistory().size(),3U); EXPECT_EQ(s.totalCash(),Money(1000));
}

TEST_F(LoanLedgerTest, MaximumPrincipalValidInterestAndUpperBoundRejectionAreExact) {
    const auto max=std::numeric_limits<std::int64_t>::max();
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(max)}});
    EXPECT_EQ(s.execute(originate(1,0,borrower,max,10001)).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(s.execute(originate(2,0,borrower,max,500)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(accrue(3,1,31)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(max/20));
    EXPECT_EQ(s.totalCash(),Money(max));
    EXPECT_EQ(s.loans().size(),1U);
}

TEST_F(LoanLedgerTest, LenderAuthorityAndDueDayOverflowAreRejectedBeforeMutatingCash) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    auto c=originate(1,0,borrower,100,500,std::numeric_limits<std::int64_t>::max()-29);
    EXPECT_EQ(s.execute(c).reason,SettlementReason::AmountOverflow);
    auto false_lender=originate(2,0,borrower);
    false_lender.actor_id=business; false_lender.controller_person_id=registry.actorByKey("owner").id;
    EXPECT_EQ(s.execute(false_lender).reason,SettlementReason::Unauthorized);
    EXPECT_TRUE(s.loans().empty());EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(1000));
}

TEST_F(LoanLedgerTest, BorrowerAndLenderViewsAreCopiesOfTheSameBusinessContract) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(originate(1,0,business,1000)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(accrue(2,1,31)).status,SettlementStatus::Succeeded);
    const auto all=s.loans();
    Money lender_principal(0),borrower_principal(0),lender_interest(0),borrower_interest(0);
    for(const auto& loan:all) {
        if(loan.lender==lender) {lender_principal=lender_principal.add(loan.principal);lender_interest=lender_interest.add(loan.accrued_interest);}
        if(loan.borrower==business) {borrower_principal=borrower_principal.add(loan.principal);borrower_interest=borrower_interest.add(loan.accrued_interest);}
    }
    EXPECT_EQ(lender_principal,borrower_principal);EXPECT_EQ(lender_interest,borrower_interest);
    auto snapshot=s.loan(LoanId(1));snapshot.principal=Money(0);
    EXPECT_EQ(s.loan(LoanId(1)).principal,Money(1000));
}

TEST(LoanRuntimeTest, ActualDailyLoanOriginationAndNextDayInterestUseOneContract) {
    std::vector<Person> people(1);people[0].money=0;people[0].daily_income=0;
    std::vector<Business> businesses(1);businesses[0].product="小麦";businesses[0].price=1;
    businesses[0].daily_production=1;
    Government government;government.money=0; LoanProvider lender;lender.money=1000;
    Market market;std::vector<TradeRoute> routes;
    for(int day=1;day<=31;++day) {
        ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
        const auto contracts=lender.activeLoans();ASSERT_EQ(contracts.size(),1U);
        EXPECT_EQ(contracts[0].borrower,*people[0].id);EXPECT_EQ(contracts[0].lender,*lender.id);
        EXPECT_EQ(contracts[0].total_interest_accrued.value(),100*500*(day-1)/300000);
        EXPECT_EQ(people[0].runtime_goods->totalCash(),1000);
    }
    EXPECT_EQ(lender.activeLoans()[0].state,LoanState::Due);
    EXPECT_EQ(lender.activeLoans()[0].total_interest_accrued,Money(5));
    EXPECT_EQ(lender.activeLoans()[0].interest_repaid,Money(5));
    EXPECT_EQ(lender.activeLoans()[0].accrued_interest,Money(0));
    // Daily phase 11 returns each realized sale profit to the owner. At phase 10
    // on day 31 the borrower therefore repays 96 (interest 5 + principal 91).
    EXPECT_EQ(lender.cash(),996);
}
