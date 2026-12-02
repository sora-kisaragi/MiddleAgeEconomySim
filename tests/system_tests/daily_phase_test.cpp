#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <optional>
#include <sstream>

using namespace economy;

namespace {
void appendTime(std::ostringstream& out,const GameTime& time) {
    out<<time.day<<':'<<static_cast<unsigned int>(time.phase)<<':'<<time.sequence_in_day;
}

std::optional<std::string> deterministicRun() {
    std::vector<Person> people(1);
    people[0].money=10;
    people[0].daily_income=1;
    std::vector<Business> businesses(1);
    businesses[0].money=2;
    businesses[0].product="小麦";
    businesses[0].price=10;
    businesses[0].stock=2;
    businesses[0].daily_production=1;
    Government government;
    government.money=0;
    LoanProvider lender;
    lender.money=100;
    Market market;
    std::vector<TradeRoute> routes;
    std::ostringstream out;
    for(int day=1;day<=3;++day) {
        if(!runOwnedDay(people,businesses,market,government,lender,routes))return std::nullopt;
        out<<"D,"<<day<<','<<people[0].cash()<<','<<businesses[0].cash()<<','
           <<government.cash()<<','<<lender.cash()<<','<<market.getPrice("小麦")<<'\n';
    }
    const auto runtime=people[0].runtime_goods;
    for(const auto& entry:runtime->history()) {
        out<<"G,"<<entry.command_id.value()<<',';appendTime(out,entry.time);
        out<<','<<entry.actor_id.value()<<','<<entry.product_id.value()<<','
           <<static_cast<int>(entry.kind)<<','<<entry.quantity.value()<<'\n';
    }
    for(const auto& entry:runtime->trades()) {
        out<<"T,"<<entry.command_id.value()<<',';appendTime(out,entry.time);
        out<<','<<entry.quote_id.value()<<','<<entry.buyer.value()<<','<<entry.seller.value()<<','
           <<entry.product.value()<<','<<entry.quantity.value()<<','<<entry.amount.value()<<'\n';
    }
    for(const auto& entry:runtime->orderHistory()) {
        out<<"O,"<<entry.event.command_id.value()<<',';appendTime(out,entry.event.time);
        out<<','<<entry.event.intent_id.value()<<','<<entry.event.order_id.value()<<','
           <<static_cast<int>(entry.event.state)<<','<<entry.event.quantity.value()<<','
           <<entry.event.amount.value()<<','<<static_cast<int>(entry.reason)<<'\n';
    }
    for(const auto& entry:runtime->incomeHistory()) {
        out<<"I,"<<entry.command_id.value()<<',';appendTime(out,entry.time);
        out<<','<<static_cast<int>(entry.kind)<<','<<entry.payer.value()<<','<<entry.recipient.value()<<','
           <<entry.gross.value()<<','<<entry.net.value()<<','<<entry.tax.value()<<'\n';
    }
    for(const auto& entry:runtime->loanHistory()) {
        out<<"N,"<<entry.command_id.value()<<',';appendTime(out,entry.time);
        out<<','<<entry.loan_id.value()<<','<<static_cast<int>(entry.kind)<<','
           <<entry.principal.value()<<','<<entry.interest_delta.value()<<'\n';
    }
    for(const auto& entry:runtime->laborHistory()) {
        out<<"L,"<<entry.command_id.value()<<',';appendTime(out,entry.time);
        out<<','<<static_cast<int>(entry.kind)<<','<<entry.worker.value()<<','<<entry.employer.value()<<','
           <<entry.units.value()<<','<<entry.wage.value()<<'\n';
    }
    return out.str();
}
} // namespace

TEST(DailyPhaseTest, SameConfigurationProducesIdenticalCommittedHistoryAndDailyValues) {
    const auto first=deterministicRun();
    const auto second=deterministicRun();
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(*first,*second);
}

TEST(DailyPhaseTest, ActualCommandsUsePurchaseMealAndDistributionPhases) {
    std::vector<Person> people(2);
    people[0].money=0;
    people[1].money=100;
    std::vector<Business> businesses(1);
    businesses[0].money=1;
    businesses[0].product="小麦";
    businesses[0].price=10;
    businesses[0].stock=2;
    businesses[0].daily_production=1;
    people[0].daily_income=1;
    Government government;
    government.money=0;
    LoanProvider lender;
    lender.money=0;
    Market market;
    std::vector<TradeRoute> routes;

    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
    const auto runtime=people[0].runtime_goods;
    const auto labor=runtime->laborHistory();
    ASSERT_FALSE(labor.empty());
    EXPECT_TRUE(std::any_of(labor.begin(),labor.end(),[](const LaborEntry& entry){
        return entry.kind==LaborEntryKind::Allocated && entry.time.phase==3;
    }));
    const auto orders=runtime->orderHistory();
    ASSERT_EQ(orders.size(),1U);
    EXPECT_EQ(orders[0].event.time.phase,8);
    bool production_at_4=false,delivery_at_8=false,consumption_at_9=false;
    for(const auto& entry:runtime->history()) {
        production_at_4|=entry.kind==GoodsEntryKind::Production && entry.time.phase==4;
        delivery_at_8|=entry.kind==GoodsEntryKind::Delivery && entry.time.phase==8;
        consumption_at_9|=entry.kind==GoodsEntryKind::Consumption && entry.time.phase==9;
    }
    EXPECT_TRUE(production_at_4);
    EXPECT_TRUE(delivery_at_8);
    EXPECT_TRUE(consumption_at_9);
    const auto income=runtime->incomeHistory();
    ASSERT_EQ(income.size(),2U);
    EXPECT_EQ(income[0].kind,IncomeKind::Wage);
    EXPECT_EQ(income[0].time.phase,3);
    EXPECT_EQ(income[1].kind,IncomeKind::ProfitDistribution);
    EXPECT_EQ(income[1].time.phase,11);
    EXPECT_EQ(people[0].cash(),9);
    EXPECT_EQ(people[1].cash(),90);
    EXPECT_EQ(businesses[0].cash(),1);
    EXPECT_EQ(government.cash(),1);
    EXPECT_EQ(runtime->totalCash(),101);
    EXPECT_EQ(market.getPrice("小麦"),9);
}

TEST(DailyPhaseTest, EmergencyLoanIsRecordedInFundingBeforeHouseholdPurchase) {
    std::vector<Person> people(1);
    people[0].money=0;
    std::vector<Business> businesses(1);
    businesses[0].product="小麦";
    businesses[0].price=10;
    businesses[0].stock=1;
    Government government;
    government.money=0;
    LoanProvider lender;
    lender.money=100;
    Market market;
    std::vector<TradeRoute> routes;

    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
    const auto runtime=people[0].runtime_goods;
    const auto loans=runtime->loanHistory();
    ASSERT_FALSE(loans.empty());
    EXPECT_EQ(loans.front().kind,LoanEntryKind::Originated);
    EXPECT_EQ(loans.front().time.phase,2);
    const auto orders=runtime->orderHistory();
    ASSERT_EQ(orders.size(),1U);
    EXPECT_EQ(orders.front().event.time.phase,8);
    EXPECT_TRUE(loans.front().time<orders.front().event.time);
    EXPECT_EQ(runtime->totalCash(),100);
}

TEST(DailyPhaseTest, MealResultChangesOnlyTheFollowingDaysLaborCapacity) {
    std::vector<Person> people(1);
    people[0].money=0;
    std::vector<Business> businesses(1);
    businesses[0].product="小麦";
    businesses[0].price=10;
    businesses[0].daily_production=1;
    Government government;
    government.money=0;
    LoanProvider lender;
    lender.money=0;
    Market market;
    std::vector<TradeRoute> routes;

    ASSERT_TRUE(runOwnedDay(people,businesses,market,government,lender,routes));
    EXPECT_EQ(people[0].labor_capacity,0);
    EXPECT_EQ(businesses[0].goodsStock(),1);
    const auto history_after_day_one=people[0].runtime_goods->history().size();
    ASSERT_TRUE(simulateDay(people,businesses,market,government,lender,routes));
    EXPECT_EQ(businesses[0].goodsStock(),1);
    EXPECT_EQ(people[0].runtime_goods->history().size(),history_after_day_one);
    EXPECT_EQ(people[0].runtime_goods->currentDay(),2U);
}
