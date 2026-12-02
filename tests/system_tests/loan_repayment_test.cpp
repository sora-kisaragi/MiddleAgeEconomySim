#include "core/settlement_service.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>

using namespace economy;
namespace {
class LoanRepaymentTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({
        {"person","person",ActorKind::Person},{"owner","owner",ActorKind::Person},
        {"business","business",ActorKind::Business,"owner"},{"vendor","vendor",ActorKind::Business,"donor"},
        {"lender","lender",ActorKind::Lender},{"donor","donor",ActorKind::Person},{"government","government",ActorKind::Government}});
    ActorId lender=registry.actorByKey("lender").id, person=registry.actorByKey("person").id,
        owner=registry.actorByKey("owner").id,business=registry.actorByKey("business").id,
        donor=registry.actorByKey("donor").id;
    std::uint64_t next=0;
    std::optional<ActorId> controller(ActorId id) {
        const auto& actor=registry.actor(id);
        return actor.kind==ActorKind::Person?std::optional<ActorId>(id):actor.owner_person_id;
    }
    LoanOriginationCommand lend(SettlementService& s,ActorId borrower,std::int64_t amount=100,
                                std::uint64_t day=1,std::int64_t grace=7,std::int64_t rate=500) {
        const auto id=++next;
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),lender,{},
            borrower,Money(amount),rate,grace};
    }
    void move(SettlementService& s,ActorId from,ActorId to,std::int64_t amount,std::uint64_t day=1) {
        const auto id=++next;
        CashTransferCommand c{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),from,
            controller(from),registry.accountFor(from).id,{{registry.accountFor(to).id,Money(amount)}}};
        ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
    LoanRepaymentCommand repay(SettlementService& s,ActorId borrower,std::uint64_t day) {
        const auto id=++next;
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,10,id),borrower,controller(borrower)};
    }
    void accrue(SettlementService& s,std::uint64_t day) {
        const auto id=++next;
        ASSERT_EQ(s.execute(LoanAccrualCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),
            GameTime(day,1,id),lender,{}}).status,SettlementStatus::Succeeded);
    }
    void equations(const LoanRecord& l) {
        EXPECT_EQ(l.original_principal,l.principal.add(l.principal_repaid).add(l.principal_written_off));
        EXPECT_EQ(l.total_interest_accrued,l.accrued_interest.add(l.interest_repaid).add(l.interest_written_off));
    }
};
}

TEST_F(LoanRepaymentTest, Day31DueDay32OverdueAndDay38FinalRecoveryThenForgiveness) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(lend(s,person)).status,SettlementStatus::Succeeded);
    move(s,person,donor,100);
    accrue(s,31);EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Due);
    ASSERT_EQ(s.execute(repay(s,person,31)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Due);
    accrue(s,32);EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Overdue);
    EXPECT_EQ(s.execute(lend(s,person,1,32)).reason,SettlementReason::BorrowingRestricted);
    accrue(s,37);ASSERT_EQ(s.execute(repay(s,person,37)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Overdue); // stopping here never forgives debt
    accrue(s,38);const auto before=s.totalCash();
    auto last=repay(s,person,38);ASSERT_EQ(s.execute(last).status,SettlementStatus::Succeeded);
    const auto loan=s.loan(LoanId(1));EXPECT_EQ(loan.state,LoanState::WrittenOff);
    EXPECT_EQ(loan.principal,Money(0));EXPECT_EQ(loan.accrued_interest,Money(0));
    EXPECT_EQ(loan.principal_written_off,Money(100));EXPECT_EQ(loan.interest_written_off,Money(5));
    EXPECT_EQ(s.totalCash(),before);equations(loan);
    std::vector<LoanState> transitions;
    for(const auto& entry:s.loanHistory()) if(entry.kind==LoanEntryKind::StateChanged)
        transitions.push_back(*entry.state_after);
    EXPECT_EQ(transitions,(std::vector<LoanState>{LoanState::Due,LoanState::Overdue,LoanState::WrittenOff}));
    const auto history=s.loanHistory().size();EXPECT_EQ(s.execute(last).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loanHistory().size(),history);
    EXPECT_EQ(s.execute(lend(s,person,1,39)).reason,SettlementReason::BorrowingRestricted);
}

TEST_F(LoanRepaymentTest, PartialRecoveryPaysInterestBeforePrincipalAndNeverReaccruesPaidInterest) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(lend(s,person)).status,SettlementStatus::Succeeded);
    move(s,person,donor,97);
    ASSERT_EQ(s.execute(repay(s,person,31)).amount,Money(3));
    auto loan=s.loan(LoanId(1));EXPECT_EQ(loan.principal,Money(100));EXPECT_EQ(loan.accrued_interest,Money(2));
    EXPECT_EQ(loan.interest_repaid,Money(3));EXPECT_EQ(loan.principal_repaid,Money(0));equations(loan);
    move(s,donor,person,12,32);
    ASSERT_EQ(s.execute(repay(s,person,32)).amount,Money(12));
    loan=s.loan(LoanId(1));EXPECT_EQ(loan.principal,Money(90));EXPECT_EQ(loan.accrued_interest,Money(0));
    EXPECT_EQ(loan.interest_repaid,Money(5));EXPECT_EQ(loan.principal_repaid,Money(10));equations(loan);
    accrue(s,33);EXPECT_EQ(s.loan(LoanId(1)).accrued_interest,Money(0));
    EXPECT_EQ(s.loan(LoanId(1)).total_interest_accrued,Money(5));EXPECT_EQ(s.totalCash(),Money(1000));
}

TEST_F(LoanRepaymentTest, ContractsAreRecoveredByDueDateThenLoanId) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(lend(s,person,50,1,7,0)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(lend(s,person,50,1,7,0)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(lend(s,person,50,2,7,0)).status,SettlementStatus::Succeeded);
    move(s,person,donor,90,2);
    ASSERT_EQ(s.execute(repay(s,person,32)).amount,Money(60));
    EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Repaid);
    EXPECT_EQ(s.loan(LoanId(2)).principal,Money(40));
    EXPECT_EQ(s.loan(LoanId(3)).principal,Money(50));
    EXPECT_EQ(s.loan(LoanId(2)).state,LoanState::Overdue);
    EXPECT_EQ(s.loan(LoanId(3)).state,LoanState::Due);
    EXPECT_EQ(s.balance(registry.accountFor(person).id),Money(0));
}

TEST_F(LoanRepaymentTest, BusinessDebtNeverUsesOwnerHouseholdAndCanSettleAfterClosure) {
    const auto vendor=registry.actorByKey("vendor").id;GoodsSetup goods;goods.products={ProductId(1)};
    goods.balances.emplace(std::make_pair(vendor,ProductId(1)),Quantity(1));
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)},
        {registry.accountFor(owner).id,Money(2000)}},{},goods);
    ASSERT_EQ(s.execute(lend(s,business)).status,SettlementStatus::Succeeded);
    const auto quote=s.publishQuote(vendor,ProductId(1),Money(100),1,1,TradeChannel::ProducerInput,{});
    const auto id=++next;ASSERT_EQ(s.execute(TradeCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),business,owner,
        quote.id,quote.price_version,Quantity(1),Money(100),false}).status,SettlementStatus::Succeeded);
    registry.closeBusiness(business);
    ASSERT_EQ(s.execute(repay(s,business,38)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::WrittenOff);
    EXPECT_EQ(s.balance(registry.accountFor(owner).id),Money(2000));
    EXPECT_EQ(s.balance(registry.accountFor(business).id),Money(0));
    EXPECT_EQ(s.totalCash(),Money(3000));equations(s.loan(LoanId(1)));
}

TEST_F(LoanRepaymentTest, ZeroGraceWritesOffOnlyAfterFinalRecoveryAtDueDate) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(lend(s,person,100,1,0)).status,SettlementStatus::Succeeded);
    move(s,person,donor,1);
    const auto result=s.execute(repay(s,person,31));EXPECT_EQ(result.amount,Money(99));
    const auto loan=s.loan(LoanId(1));EXPECT_EQ(loan.state,LoanState::WrittenOff);
    EXPECT_EQ(loan.interest_repaid,Money(5));EXPECT_EQ(loan.principal_repaid,Money(94));
    EXPECT_EQ(loan.principal_written_off,Money(6));EXPECT_EQ(loan.interest_written_off,Money(0));
    EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(999));
    EXPECT_EQ(s.totalCash(),Money(1000));equations(loan);
}

TEST_F(LoanRepaymentTest, FullRepaymentRetainsContractAndDoesNotBanLaterNewBorrowing) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)},
        {registry.accountFor(donor).id,Money(5)}});
    ASSERT_EQ(s.execute(lend(s,person)).status,SettlementStatus::Succeeded);
    move(s,donor,person,5,31);
    ASSERT_EQ(s.execute(repay(s,person,31)).amount,Money(105));
    EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Repaid);equations(s.loan(LoanId(1)));
    accrue(s,100);EXPECT_EQ(s.loan(LoanId(1)).total_interest_accrued,Money(5));
    ASSERT_EQ(s.execute(lend(s,person,1,101)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.loans().size(),2U);EXPECT_EQ(s.totalCash(),Money(1005));
}

TEST_F(LoanRepaymentTest, EarlyRepaymentAndUnauthorizedControllerCannotChangeDebtOrCash) {
    SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}});
    ASSERT_EQ(s.execute(lend(s,person)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(repay(s,person,30)).reason,SettlementReason::LoanNotDue);
    auto wrong=repay(s,person,31);wrong.controller_person_id=owner;
    EXPECT_EQ(s.execute(wrong).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.loan(LoanId(1)).principal,Money(100));EXPECT_EQ(s.balance(registry.accountFor(person).id),Money(100));
    EXPECT_EQ(s.loanHistory().size(),1U);
}

TEST_F(LoanRepaymentTest, FaultsRollbackFinalRecoveryForgivenessCashAndHistoryAndRetryIsIdempotent) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,
                    SettlementStage::AfterInput,SettlementStage::BeforePublish}) {
        bool fail=false;
        SettlementService s(registry,{{registry.accountFor(lender).id,Money(1000)}},
            [&](SettlementStage point){if(fail&&point==stage)throw std::bad_alloc();});
        ASSERT_EQ(s.execute(lend(s,person)).status,SettlementStatus::Succeeded);
        move(s,person,donor,100);move(s,donor,person,7,38);
        auto c=repay(s,person,38);const auto version=s.stateVersion(),processed=s.processedCount();
        const auto history=s.loanHistory().size();fail=true;
        EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.balance(registry.accountFor(person).id),Money(7));
        EXPECT_EQ(s.balance(registry.accountFor(lender).id),Money(900));
        EXPECT_EQ(s.loan(LoanId(1)).principal,Money(100));EXPECT_EQ(s.loan(LoanId(1)).state,LoanState::Active);
        EXPECT_EQ(s.loanHistory().size(),history);EXPECT_EQ(s.stateVersion(),version);EXPECT_EQ(s.processedCount(),processed);
        fail=false;ASSERT_EQ(s.execute(c).amount,Money(7));
        const auto loan=s.loan(LoanId(1));EXPECT_EQ(loan.state,LoanState::WrittenOff);
        EXPECT_EQ(loan.interest_repaid,Money(5));EXPECT_EQ(loan.principal_repaid,Money(2));
        EXPECT_EQ(loan.principal_written_off,Money(98));equations(loan);
        const auto size=s.loanHistory().size();EXPECT_EQ(s.execute(c).amount,Money(7));
        EXPECT_EQ(s.loanHistory().size(),size);EXPECT_EQ(s.totalCash(),Money(1000));
    }
}

TEST(LoanRepaymentRuntimeTest, ActualDailyPathRecoversAndWritesOffWithoutCreatingNewOverdueLoans) {
    std::vector<Person> people(1);people[0].money=0;people[0].daily_income=0;
    std::vector<Business> businesses(1);businesses[0].product="小麦";businesses[0].price=1;
    businesses[0].daily_production=1;
    Government government;government.money=0;LoanProvider lender;lender.money=1000;
    Market market;std::vector<TradeRoute> routes;
    for(int day=1;day<=39;++day) {
        ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
        const auto contracts=people[0].runtime_goods->loans();ASSERT_EQ(contracts.size(),1U);
        if(day==31) {EXPECT_EQ(contracts[0].state,LoanState::Due);EXPECT_EQ(contracts[0].principal,Money(9));}
        if(day==32 || day==37) { EXPECT_EQ(contracts[0].state,LoanState::Overdue); }
        if(day>=38) { EXPECT_EQ(contracts[0].state,LoanState::WrittenOff); }
        EXPECT_EQ(people[0].runtime_goods->totalCash(),1000);
    }
    const auto history=people[0].runtime_goods->loanHistory();
    EXPECT_TRUE(std::any_of(history.begin(),history.end(),[](const LoanEntry& entry){
        return entry.time.day==31 && entry.time.phase==10 &&
            (entry.kind==LoanEntryKind::InterestRepaid || entry.kind==LoanEntryKind::PrincipalRepaid);
    }));
    EXPECT_TRUE(lender.activeLoans().empty());EXPECT_EQ(lender.cash(),996);
    EXPECT_FALSE(lender.provideLoan(&people[0],1));
}
