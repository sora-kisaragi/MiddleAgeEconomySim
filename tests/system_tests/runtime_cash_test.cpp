#include "../cash_fixture.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>

using namespace economy;

TEST(RuntimeCashTest, InitialHouseholdCapitalAndEveryRuntimeTransferKeepM0) {
    Person owner; owner.money=400;
    Business business; Government government; LoanProvider lender;
    const auto ledger=bindCash({&owner,&business,&government,&lender});
    EXPECT_EQ(ledger->initialCash(),400);
    ASSERT_TRUE(owner.contributeCapital(&business,200)); // capital, not a second allocation
    ASSERT_TRUE(owner.transferMoneyTo(&lender,100));
    EXPECT_EQ(ledger->totalCash(),400); EXPECT_TRUE(ledger->audit());
    ASSERT_TRUE(owner.provideService(&business,"work",50));
    EXPECT_EQ(ledger->totalCash(),400);
    government.tax_rate=10;
    ASSERT_FALSE(government.collectTax(&owner));
    EXPECT_EQ(ledger->incomeTax(*owner.id).income,Money(50));
    EXPECT_EQ(ledger->incomeTax(*owner.id).tax,Money(5));
    EXPECT_EQ(ledger->totalCash(),400);
    government.sector_subsidies["farm"]=10; business.sector="farm";
    ledger->beginDay();
    ASSERT_TRUE(government.freezeBudget({business}));
    ASSERT_TRUE(government.spendBudget());
    ASSERT_TRUE(lender.provideLoan(&owner,40));
    EXPECT_EQ(lender.activeLoans().size(),1U);
    EXPECT_EQ(ledger->totalCash(),400); // loan principal is a claim, not extra cash
    ASSERT_FALSE(ledger->transferMany(*business.id,{{*owner.id,5},{*government.id,5},{*lender.id,5}}));
    EXPECT_EQ(ledger->totalCash(),400); EXPECT_TRUE(ledger->audit());
    EXPECT_EQ(owner.cash()+business.cash()+government.cash()+lender.cash(),400);
    const auto cash=owner.cash();
    owner.money=std::numeric_limits<std::int64_t>::max(); // stale Day0 input ignored
    EXPECT_EQ(owner.cash(),cash); EXPECT_EQ(ledger->totalCash(),400);
    EXPECT_THROW(owner.setOpeningCash(10), std::logic_error);
    EXPECT_EQ(owner.cash(), cash);
    EXPECT_THROW(owner.addMoney(1),std::logic_error);
    EXPECT_THROW(owner.updateDaily(),std::logic_error);
}

TEST(RuntimeCashTest, FailedBatchInvalidReferenceAndNegativeAmountNeverPartiallyApply) {
    Person payer; payer.money=100; Person a,b;
    auto ledger=bindCash({&payer,&a,&b});
    EXPECT_FALSE(ledger->transferMany(*payer.id,{{*a.id,20},{ActorId(999),30}}));
    EXPECT_FALSE(ledger->transferMany(*payer.id,{{*a.id,60},{*b.id,60}}));
    EXPECT_FALSE(ledger->transferMany(*payer.id,{{*a.id,std::numeric_limits<std::int64_t>::max()},{*b.id,1}}));
    EXPECT_FALSE(payer.transferMoneyTo(&a,-1));
    EXPECT_EQ(payer.cash(),100); EXPECT_EQ(a.cash(),0); EXPECT_EQ(b.cash(),0);
    EXPECT_EQ(ledger->totalCash(),100); EXPECT_TRUE(ledger->audit());
    ASSERT_TRUE(payer.transferMoneyTo(&a,100));
    EXPECT_EQ(payer.cash(),0); EXPECT_EQ(a.cash(),100);
}

TEST(RuntimeCashTest, InvalidInitialAllocationIsRejectedBeforeRuntimeExists) {
    Person a,b;
    EXPECT_THROW(a.setOpeningCash(-1), std::invalid_argument);
    EXPECT_EQ(a.cash(), 0);
    a.money=-1;
    EXPECT_THROW(bindCash({&a,&b}),std::invalid_argument);
    EXPECT_FALSE(a.runtime_goods); EXPECT_FALSE(b.runtime_goods);
    a.money=std::numeric_limits<std::int64_t>::max(); b.money=1;
    EXPECT_THROW(bindCash({&a,&b}),std::overflow_error);
    EXPECT_FALSE(a.runtime_goods); EXPECT_FALSE(b.runtime_goods);
    b.money=0;
    auto ledger=bindCash({&a,&b});
    ASSERT_TRUE(a.transferMoneyTo(&b,std::numeric_limits<std::int64_t>::max()));
    EXPECT_EQ(ledger->totalCash(),std::numeric_limits<std::int64_t>::max());
}

TEST(RuntimeCashTest, RetiredUnboundCashExecutionCannotCreateDestroyOrTransferFunds) {
    Person person; person.money=100; person.daily_income=10;
    Business business; business.money=100; business.workers=1;
    EXPECT_THROW(person.addMoney(10),std::logic_error);
    EXPECT_THROW(person.addMoney(-200),std::logic_error);
    EXPECT_THROW(person.updateDaily(),std::logic_error);
    EXPECT_THROW(business.payWorkers(10),std::logic_error);
    EXPECT_FALSE(person.transferMoneyTo(&business,50));
    EXPECT_EQ(person.cash(),100); EXPECT_EQ(business.cash(),100);
}

TEST(RuntimeCashTest, ActualDailyEntryKeepsFixedTotalAcrossProductionTaxWagesAndPurchases) {
    std::vector<Person> people(1); people[0].money=100; people[0].daily_income=20;
    std::vector<Business> businesses(1); businesses[0].money=200;
    businesses[0].product="小麦"; businesses[0].price=5; businesses[0].daily_production=2;
    Government government; government.money=50;
    LoanProvider lender; lender.money=50;
    Market market; std::vector<TradeRoute> routes;
    // This fixture only binds once; every later day uses the same fixed M0.
    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
    const auto ledger=people[0].runtime_goods;
    EXPECT_EQ(ledger->initialCash(),400);
    for(int day=0;day<9;++day) {
        ASSERT_TRUE(simulateDay(people,businesses,market,government,lender,routes));
        EXPECT_EQ(ledger->totalCash(),400); EXPECT_TRUE(ledger->audit());
        EXPECT_EQ(people[0].cash()+businesses[0].cash()+government.cash()+lender.cash(),400);
    }
}
