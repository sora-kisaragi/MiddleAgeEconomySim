#include "market/loan.h"
#include <gtest/gtest.h>
#include <limits>
#include <type_traits>

using namespace economy;
static_assert(!std::is_assignable_v<decltype(LoanRecord::lender)&,std::int64_t>);
static_assert(!std::is_assignable_v<decltype(LoanRecord::borrower)&,AccountId>);

TEST(LoanMathTest, ContractRateIsForThirtyDaysWithNoOriginationDayInterest) {
    EXPECT_EQ(cumulativeLoanInterest(Money(1000),500,0),Money(0));
    EXPECT_EQ(cumulativeLoanInterest(Money(1000),500,1),Money(1));
    EXPECT_EQ(cumulativeLoanInterest(Money(1000),500,30),Money(50));
    EXPECT_EQ(cumulativeLoanInterest(Money(1000),500,3000),Money(50));
}
TEST(LoanMathTest, SmallDailyFractionsAccumulateWithoutDisappearing) {
    std::int64_t sum=0,previous=0;
    for (std::uint64_t day=1;day<=30;++day) {
        const auto current=cumulativeLoanInterest(Money(101),500,day).value();
        sum+=current-previous; previous=current;
    }
    EXPECT_EQ(sum,5);
}
TEST(LoanMathTest, LargeIntermediateProductCanProduceValidInt64Result) {
    const auto max=std::numeric_limits<std::int64_t>::max();
    EXPECT_EQ(cumulativeLoanInterest(Money(max),500,30),Money(max/20));
}
TEST(LoanMathTest, UpperBoundAndNegativeRatesAreRejected) {
    EXPECT_THROW(cumulativeLoanInterest(Money(1),-1,30),std::invalid_argument);
    EXPECT_THROW(cumulativeLoanInterest(Money(std::numeric_limits<std::int64_t>::max()),10001,30),std::overflow_error);
}
TEST(LoanMathTest, ZeroRateAndZeroPrincipalNeverCreateInterest) {
    EXPECT_EQ(cumulativeLoanInterest(Money(10),0,30),Money(0));
    EXPECT_EQ(cumulativeLoanInterest(Money(0),std::numeric_limits<std::int64_t>::max(),30),Money(0));
}
