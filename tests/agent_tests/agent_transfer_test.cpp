#include "../cash_fixture.h"
#include <gtest/gtest.h>
#include <limits>
#include "agent/agent.h"

TEST(AgentTransferTest, InvalidTransferLeavesBalancesUnchangedBeforeExactBalancePayment) {
    Agent payer;
    Agent recipient;
    payer.money = 10;
    recipient.money = 7;

    bindCash({&payer,&recipient});
    EXPECT_FALSE(payer.transferMoneyTo(nullptr, 1));
    EXPECT_EQ(payer.cash(), 10);
    EXPECT_FALSE(payer.transferMoneyTo(&payer, 1));
    EXPECT_EQ(payer.cash(), 10);
    EXPECT_FALSE(payer.transferMoneyTo(&recipient, -1));
    EXPECT_EQ(payer.cash(), 10);
    EXPECT_EQ(recipient.cash(), 7);
    EXPECT_FALSE(payer.transferMoneyTo(&recipient, 11));
    EXPECT_EQ(payer.cash(), 10);
    EXPECT_EQ(recipient.cash(), 7);

    ASSERT_TRUE(payer.transferMoneyTo(&recipient, 10));
    EXPECT_EQ(payer.cash(), 0);
    EXPECT_EQ(recipient.cash(), 17);
}

TEST(AgentTransferTest, DirectTrade_RecipientOverflow_LeavesBothBalancesUnchanged) {
    Agent buyer;
    Agent seller;
    buyer.money = 100;
    seller.money = std::numeric_limits<int64_t>::max();
    EXPECT_FALSE(buyer.directTrade(&seller, "grain", 1, 10));
    EXPECT_EQ(buyer.cash(), 100);
    EXPECT_EQ(seller.cash(), std::numeric_limits<int64_t>::max());
}

TEST(AgentTransferTest, RequestLoan_BorrowerOverflow_LeavesBothBalancesUnchanged) {
    Agent borrower;
    Agent lender;
    borrower.money = std::numeric_limits<int64_t>::max();
    lender.money = 100;
    EXPECT_FALSE(borrower.requestLoan(&lender, 10, 0.0f));
    EXPECT_EQ(borrower.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_EQ(lender.cash(), 100);
}

TEST(AgentTransferTest, Service_ProviderOverflow_LeavesBothBalancesUnchanged) {
    Agent provider;
    Agent client;
    provider.money = std::numeric_limits<int64_t>::max();
    client.money = 100;
    EXPECT_FALSE(provider.provideService(&client, "consultation", 10));
    EXPECT_EQ(provider.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_EQ(client.cash(), 100);
}

TEST(AgentTransferTest, DirectTrade_InvalidQuantityOrPrice_IsRejected) {
    Agent buyer;
    Agent seller;
    buyer.money = 100;
    for (int quantity : {0, -1}) {
        EXPECT_FALSE(buyer.directTrade(&seller, "grain", quantity, 10));
        EXPECT_EQ(buyer.cash(), 100);
        EXPECT_EQ(seller.cash(), 0);
    }
    EXPECT_FALSE(buyer.directTrade(&seller, "grain", 1, -10));
    EXPECT_EQ(buyer.cash(), 100);
    EXPECT_EQ(seller.cash(), 0);
}

TEST(AgentTransferTest, DirectTrade_OverflowingTotal_IsRejected) {
    Agent buyer;
    Agent seller;
    buyer.money = std::numeric_limits<int64_t>::max();
    EXPECT_FALSE(buyer.directTrade(&seller, "grain", 2, std::numeric_limits<int64_t>::max()));
    EXPECT_EQ(buyer.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_EQ(seller.cash(), 0);
}

TEST(AgentTransferTest, DirectTrade_MaximumTotalStillRequiresGoodsOwnership) {
    Agent buyer;
    Agent seller;
    buyer.money = std::numeric_limits<int64_t>::max();
    EXPECT_FALSE(buyer.directTrade(&seller, "grain", 1, buyer.cash()));
    EXPECT_EQ(buyer.cash(), std::numeric_limits<int64_t>::max());
    EXPECT_EQ(seller.cash(), 0);
}

TEST(AgentTransferTest, ZeroCostTradeAndService_PreserveBalances) {
    Agent buyer;
    Agent seller;
    EXPECT_FALSE(buyer.directTrade(&seller, "grain", 1, 0));
    bindCash({&buyer,&seller});
    EXPECT_TRUE(seller.provideService(&buyer, "advice", 0));
    EXPECT_EQ(buyer.cash(), 0);
    EXPECT_EQ(seller.cash(), 0);
}

TEST(AgentTransferTest, Loan_NonFiniteRate_IsRejected) {
    Agent borrower;
    Agent lender;
    lender.money = 100;
    for (float rate : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        EXPECT_FALSE(borrower.requestLoan(&lender, 10, rate));
        EXPECT_EQ(borrower.cash(), 0);
        EXPECT_EQ(lender.cash(), 100);
    }
}
