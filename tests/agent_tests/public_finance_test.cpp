#include "../cash_fixture.h"
#include <gtest/gtest.h>
#include <limits>
#include "agent/government.h"
#include "agent/loan_provider.h"

TEST(PublicFinanceTest, Tax_RecipientOverflow_PreservesBothBalances) {
    Government government;
    government.money = std::numeric_limits<int64_t>::max();
    Person citizen;
    citizen.money = 1000;
    EXPECT_FALSE(government.collectTax(&citizen));
    EXPECT_EQ(citizen.cash(), 1000);
    EXPECT_EQ(government.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_FLOAT_EQ(government.approval_rating, 50.0f);
}

TEST(PublicFinanceTest, Tax_LargeBalanceIsNotTaxableWithoutIncome) {
    Government government;
    Person citizen;
    citizen.money = std::numeric_limits<int64_t>::max();
    bindCash({&government,&citizen});
    EXPECT_FALSE(government.collectTax(&citizen));
    EXPECT_EQ(government.cash(), 0);
    EXPECT_EQ(citizen.cash(), std::numeric_limits<int64_t>::max());
}

TEST(PublicFinanceTest, Tax_InvalidRates_AreRejectedForPeopleAndBusinesses) {
    Government government;
    Person citizen;
    Business business;
    citizen.money = business.money = 2000;
    for (int rate : {-1, 101, std::numeric_limits<int>::max()}) {
        government.tax_rate = rate;
        EXPECT_FALSE(government.collectTax(&citizen));
        EXPECT_FALSE(government.collectTax(&business));
        EXPECT_EQ(citizen.cash(), 2000);
        EXPECT_EQ(business.cash(), 2000);
        EXPECT_EQ(government.cash(), 0);
    }
}

TEST(PublicFinanceTest, Subsidy_InvalidAmounts_AreRejectedWithoutRecordingPolicy) {
    Government government;
    government.money = 1000;
    Business business;
    business.sector = "farm";
    for (float amount : {-1.0f, 0.0f, 0.5f, std::numeric_limits<float>::infinity(),
                         std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::max()}) {
        government.sector_subsidies["farm"] = amount;
        EXPECT_FALSE(government.implementPolicy("subsidy", &business));
        EXPECT_EQ(government.cash(), 1000);
        EXPECT_EQ(business.cash(), 0);
        EXPECT_TRUE(government.policies.empty());
    }
}

TEST(PublicFinanceTest, Subsidy_RecipientOverflow_DoesNotRecordOrTransfer) {
    Government government;
    government.money = 1000;
    government.sector_subsidies["farm"] = 50;
    Business business;
    business.sector = "farm";
    business.money = std::numeric_limits<int64_t>::max();
    EXPECT_FALSE(government.implementPolicy("subsidy", &business));
    EXPECT_EQ(government.cash(), 1000);
    EXPECT_EQ(business.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_TRUE(government.policies.empty());
}

TEST(PublicFinanceTest, PriceControl_LargePrice_StaysIn64BitRange) {
    Government government;
    Business business;
    business.price = std::numeric_limits<int64_t>::max();
    EXPECT_TRUE(government.implementPolicy("price_control", &business));
    EXPECT_EQ(business.price, 8301034833169298226LL);
}

TEST(PublicFinanceTest, ApprovalRating_RemainsWithinBounds) {
    Government government;
    government.money = 1000;
    government.approval_rating = 99;
    government.sector_subsidies["farm"] = 50;
    Business business;
    business.sector = "farm";
    Person citizen; citizen.money=1000;
    bindCash({&government,&business,&citizen});
    business.price=100;
    EXPECT_TRUE(government.implementPolicy("price_control", &business));
    EXPECT_FLOAT_EQ(government.approval_rating, 100.0f);
    government.approval_rating = 0;

    EXPECT_FALSE(government.collectTax(&citizen));
    EXPECT_FLOAT_EQ(government.approval_rating, 0.0f);
}

TEST(PublicFinanceTest, Loan_BorrowerOverflow_PreservesBalancesAndLoanList) {
    LoanProvider lender;
    lender.money = 100;
    Agent borrower;
    borrower.money = std::numeric_limits<int64_t>::max();
    EXPECT_FALSE(lender.provideLoan(&borrower, 10));
    EXPECT_EQ(lender.cash(), 100);
    EXPECT_EQ(borrower.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_TRUE(lender.activeLoans().empty());
}

TEST(PublicFinanceTest, Loan_InvalidRateOrSelf_IsRejected) {
    LoanProvider lender;
    lender.money = 100;
    EXPECT_FALSE(lender.provideLoan(&lender, 10));
    Agent borrower;
    bindCash({&lender,&borrower});
    lender.contract_rate_basis_points = -1;
    EXPECT_FALSE(lender.provideLoan(&borrower,10));
    EXPECT_EQ(lender.cash(),100);
    EXPECT_EQ(borrower.cash(),0);
    EXPECT_TRUE(lender.activeLoans().empty());
}

TEST(PublicFinanceTest, Loan_MaximumPrincipal_IsRecordedAndTransferred) {
    LoanProvider lender;
    lender.id = economy::ActorId(1);
    lender.money = std::numeric_limits<int64_t>::max();
    Agent borrower;
    borrower.id = economy::ActorId(2);
    bindCash({&lender,&borrower});
    EXPECT_TRUE(lender.provideLoan(&borrower, std::numeric_limits<int64_t>::max()));
    EXPECT_EQ(lender.cash(), 0);
    EXPECT_EQ(borrower.cash(), std::numeric_limits<int64_t>::max());
    ASSERT_EQ(lender.activeLoans().size(), 1u);
    EXPECT_EQ(lender.activeLoans()[0].principal.value(), std::numeric_limits<int64_t>::max());
}

TEST(PublicFinanceTest, Loan_MissingIdentity_PreservesBalancesAndLoanList) {
    LoanProvider lender;
    lender.money = 100;
    Agent borrower;
    borrower.money = 10;

    EXPECT_FALSE(lender.provideLoan(&borrower, 50));
    EXPECT_EQ(lender.cash(), 100);
    EXPECT_EQ(borrower.cash(), 10);
    EXPECT_TRUE(lender.activeLoans().empty());

    lender.id = economy::ActorId(1);
    EXPECT_FALSE(lender.provideLoan(&borrower, 50));
    EXPECT_EQ(lender.cash(), 100);
    EXPECT_EQ(borrower.cash(), 10);
    EXPECT_TRUE(lender.activeLoans().empty());
}

TEST(PublicFinanceTest, TaxRateEndpointsAndFractionalRoundingUseFixedIncomeRule) {
    using namespace economy;
    EXPECT_EQ(splitIncomeTax(Money(0),Money(0),Money(199),0).tax,Money(0));
    EXPECT_EQ(splitIncomeTax(Money(0),Money(0),Money(199),3300).tax,Money(65));
    EXPECT_EQ(splitIncomeTax(Money(0),Money(0),Money(199),10000).tax,Money(199));
    Government government;Person citizen;citizen.money=199;
    auto runtime=bindCash({&government,&citizen});
    government.tax_rate=100; // changing legacy input cannot change a fixed run
    EXPECT_EQ(runtime->taxBasisPoints(),1000);
    EXPECT_FALSE(government.collectTax(&citizen));EXPECT_EQ(citizen.cash(),199);
}

TEST(PublicFinanceTest, Subsidy_FractionAndLargeValidAmount) {
    Government government;Business business;business.sector="farm";
    government.money=std::numeric_limits<int64_t>::max();government.daily_budget=government.money;
    government.sector_subsidies["farm"]=50.75f;
    auto runtime=bindCash({&government,&business});
    ASSERT_TRUE(government.freezeBudget({business}));ASSERT_TRUE(government.spendBudget());
    EXPECT_EQ(business.cash(),50);
    const float large=std::nextafter(9223372036854775808.0f,0.0f);
    government.sector_subsidies["farm"]=large;runtime->beginDay();
    ASSERT_TRUE(government.freezeBudget({business}));ASSERT_TRUE(government.spendBudget());
    EXPECT_EQ(business.cash(),50+static_cast<int64_t>(large));
    EXPECT_EQ(government.cash(),std::numeric_limits<int64_t>::max()-business.cash());
    government.sector_subsidies["farm"]=9223372036854775808.0f;runtime->beginDay();
    EXPECT_FALSE(government.freezeBudget({business}));EXPECT_EQ(runtime->spendingHistory().size(),2U);
}

TEST(PublicFinanceTest, Subsidy_InsufficientTreasury_PreservesPolicyAndApproval) {
    Government government;
    government.money = 49;
    government.sector_subsidies["farm"] = 50;
    Business business;
    business.sector = "farm";
    EXPECT_FALSE(government.implementPolicy("subsidy", &business));
    EXPECT_EQ(government.cash(), 49);
    EXPECT_EQ(business.cash(), 0);
    EXPECT_TRUE(government.policies.empty());
    EXPECT_FLOAT_EQ(government.approval_rating, 50.0f);
}
