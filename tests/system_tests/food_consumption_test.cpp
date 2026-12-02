#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
#include "system/simulation.h"

class FoodConsumptionTest : public ::testing::Test {
protected:
    void SetUp() override {
        people.resize(1);
        businesses.resize(1);
        businesses[0].product = "小麦";
        businesses[0].price = 10;
    }
    void runDay() {
        ASSERT_TRUE(runOwnedDay(people, businesses, market, government, lender, routes));
    }
    std::vector<Person> people;
    std::vector<Business> businesses;
    Market market;
    Government government;
    LoanProvider lender;
    std::vector<TradeRoute> routes;
};

TEST_F(FoodConsumptionTest, NoFood_DoesNotConsumeToolsOrRaiseSatisfaction) {
    people[0].inventory = {"道具"};
    runDay();
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "道具"), 1);
    EXPECT_EQ(people[0].satisfaction, 45);
}
TEST_F(FoodConsumptionTest, StoredFood_ConsumesOnlyOneAndKeepsOtherItems) {
    people[0].inventory = {"道具", "小麦", "パン", "小麦"};
    runDay();
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "道具"), 1);
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "小麦"), 1);
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "パン"), 1);
    EXPECT_TRUE(people[0].runtime_goods->audit());
    EXPECT_EQ(people[0].satisfaction, 60);
}
TEST_F(FoodConsumptionTest, PurchasedFood_IsConsumedWithoutRemovingTools) {
    people[0].inventory = {"道具"};
    people[0].money = 100;
    businesses[0].stock = 1;
    runDay();
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "道具"), 1);
    EXPECT_EQ(people[0].satisfaction, 60);
    EXPECT_EQ(people[0].cash(), 99);
    EXPECT_EQ(businesses[0].cash(), 0);
    EXPECT_EQ(government.cash(),1);
    EXPECT_EQ(businesses[0].goodsStock(), 0);
}
TEST_F(FoodConsumptionTest, FoodReserve_LastTwoDaysThenHunger) {
    people[0].inventory = {"道具", "小麦", "小麦"};
    runDay();
    EXPECT_EQ(people[0].satisfaction, 60);
    runDay();
    EXPECT_EQ(people[0].satisfaction, 70);
    runDay();
    EXPECT_EQ(people[0].satisfaction, 65);
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id, "道具"), 1);
}

TEST_F(FoodConsumptionTest, HeldBreadMeetsNeedWithoutBuyingExtraWheat) {
    people[0].inventory={"パン"};people[0].money=100;businesses[0].stock=1;
    runDay();
    EXPECT_EQ(people[0].cash(),100);EXPECT_EQ(businesses[0].cash(),0);
    EXPECT_EQ(businesses[0].goodsStock(),1);
    EXPECT_EQ(people[0].runtime_goods->balance(*people[0].id,"パン"),0);
    EXPECT_EQ(people[0].satisfaction,60);
    const auto intent=people[0].runtime_goods->foodIntent(*people[0].id);ASSERT_TRUE(intent);
    EXPECT_EQ(intent->held_credit,economy::Quantity(1));EXPECT_EQ(intent->required_purchase,economy::Quantity(0));
}

TEST_F(FoodConsumptionTest, BreadReplacesUnfilledWheatOrderWithinTheSameActualDailyIntent) {
    people[0].money=100;businesses[0].stock=0;
    Business bakery;bakery.product="パン";bakery.price=10;bakery.stock=1;businesses.push_back(bakery);
    runDay();
    EXPECT_EQ(people[0].cash(),99);EXPECT_EQ(businesses[0].cash(),0);EXPECT_EQ(businesses[1].cash(),0);
    EXPECT_EQ(government.cash(),1);
    EXPECT_EQ(people[0].satisfaction,60);
    const auto runtime=people[0].runtime_goods;const auto intent=runtime->foodIntent(*people[0].id);ASSERT_TRUE(intent);
    EXPECT_EQ(intent->fulfilled,economy::Quantity(1));EXPECT_EQ(intent->spent,economy::Money(10));
    EXPECT_EQ(runtime->intentProductDemand("小麦"),0);EXPECT_EQ(runtime->intentProductDemand("パン"),1);
    EXPECT_EQ(runtime->foodDemand(intent->id),1);EXPECT_TRUE(runtime->audit());
}
