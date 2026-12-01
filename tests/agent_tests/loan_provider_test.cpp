#include "../cash_fixture.h"
#include <gtest/gtest.h>
#include "agent/loan_provider.h"
#include "agent/person.h"

class LoanProviderTest : public ::testing::Test {
protected:
    void SetUp() override {
        lender = new LoanProvider();
        borrower = new Person();
        
        // 基本設定
        lender->id = economy::ActorId(1);
        lender->money = 1000;
        lender->contract_rate_basis_points = 500;
        
        borrower->id = economy::ActorId(2);
        borrower->money = 100;
    }

    void TearDown() override {
        delete lender;
        delete borrower;
    }

    LoanProvider* lender;
    Person* borrower;
};

TEST_F(LoanProviderTest, Creation) {
    LoanProvider provider;
    EXPECT_FALSE(provider.id.has_value());
    EXPECT_EQ(provider.cash(), 0);
    EXPECT_TRUE(provider.activeLoans().empty());
    EXPECT_EQ(provider.contract_rate_basis_points, 500);
}

TEST_F(LoanProviderTest, ProvideLoan_Success) {
    int loan_amount = 500;
    bindCash({lender,borrower});
    bool result = lender->provideLoan(borrower, loan_amount);
    
    EXPECT_TRUE(result);
    EXPECT_EQ(lender->cash(), 500); // 1000 - 500
    EXPECT_EQ(borrower->cash(), 600); // 100 + 500
    EXPECT_EQ(lender->activeLoans().size(), 1);
    
    const auto loan = lender->activeLoans()[0];
    EXPECT_EQ(loan.lender, *lender->id);
    EXPECT_EQ(loan.borrower, *borrower->id);
    EXPECT_EQ(loan.principal.value(), loan_amount);
    EXPECT_EQ(loan.rate_basis_points, lender->contract_rate_basis_points);
    EXPECT_EQ(loan.state, economy::LoanState::Active);
}

TEST_F(LoanProviderTest, ProvideLoan_InsufficientFunds) {
    int loan_amount = 2000; // lenderの所持金以上
    bindCash({lender,borrower});
    bool result = lender->provideLoan(borrower, loan_amount);
    
    EXPECT_FALSE(result);
    EXPECT_EQ(lender->cash(), 1000); // 変化なし
    EXPECT_EQ(borrower->cash(), 100); // 変化なし
    EXPECT_TRUE(lender->activeLoans().empty());
}

TEST_F(LoanProviderTest, ProvideLoan_InvalidAmount) {
    bindCash({lender,borrower});
    bool result = lender->provideLoan(borrower, 0);
    EXPECT_FALSE(result);
    
    result = lender->provideLoan(borrower, -100);
    EXPECT_FALSE(result);
    
    EXPECT_EQ(lender->cash(), 1000); // 変化なし
    EXPECT_EQ(borrower->cash(), 100); // 変化なし
    EXPECT_TRUE(lender->activeLoans().empty());
}

TEST_F(LoanProviderTest, ProvideLoan_NullBorrower) {
    bindCash({lender,borrower});
    bool result = lender->provideLoan(nullptr, 500);
    EXPECT_FALSE(result);
    EXPECT_EQ(lender->cash(), 1000); // 変化なし
    EXPECT_TRUE(lender->activeLoans().empty());
}
