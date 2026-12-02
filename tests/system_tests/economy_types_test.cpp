#include "core/economy_types.h"

#include <gtest/gtest.h>
#include <limits>
#include <type_traits>

using namespace economy;

static_assert(!std::is_convertible<ActorId, AccountId>::value, "ID kinds must not be interchangeable");
static_assert(!std::is_convertible<Money, Quantity>::value, "units must not be interchangeable");
static_assert(!std::is_convertible<std::int64_t, Money>::value, "amount conversion must be explicit");
static_assert(!std::is_constructible_v<ActorId, double>, "IDs cannot round floating-point input");
static_assert(!std::is_constructible_v<Money, double>, "money cannot round floating-point input");
static_assert(!std::is_constructible_v<Quantity, double>, "quantity cannot round floating-point input");
static_assert(!std::is_constructible_v<Rate, double, int>, "rates use two integers");
static_assert(!std::is_constructible_v<Rate, int, double>, "rates use two integers");
static_assert(!std::is_constructible_v<GameTime, int, double, int>, "time uses integer phases");

template <typename T, typename = void>
struct AllowsFractionalOperations : std::false_type {};
template <typename T>
struct AllowsFractionalOperations<T, std::void_t<decltype(std::declval<T>().multiply(0.5))>>
    : std::true_type {};
static_assert(!AllowsFractionalOperations<Money>::value, "money multiplication uses integer coefficients");
static_assert(!AllowsFractionalOperations<Quantity>::value, "quantity multiplication uses integer coefficients");

TEST(EconomyTypesTest, TypedIdsRejectZeroAndPreserveConfigurationOrderIndependence) {
    EXPECT_THROW(ActorId(0), std::invalid_argument);
    EXPECT_THROW(ActorId(std::uint64_t{1} << 63), std::invalid_argument);
    const auto first = assignStableIds<ActorTag>({"merchant", "farmer", "baker"});
    const auto second = assignStableIds<ActorTag>({"baker", "merchant", "farmer"});
    EXPECT_EQ(first.at("baker"), second.at("baker"));
    EXPECT_EQ(first.at("baker").value(), 1U);
    EXPECT_EQ(first.at("merchant").value(), 3U);
    EXPECT_THROW((assignStableIds<ActorTag>({"baker", "baker"})), std::invalid_argument);
    EXPECT_THROW((assignStableIds<ActorTag>({""})), std::invalid_argument);
}

TEST(EconomyTypesTest, AmountsRejectNegativeAndCheckIntermediateArithmetic) {
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    EXPECT_THROW(Money(-1), std::invalid_argument);
    EXPECT_THROW(Quantity(-1), std::invalid_argument);
    EXPECT_EQ(Money(8).add(Money(3)).value(), 11);
    EXPECT_EQ(Quantity(8).subtract(Quantity(3)).value(), 5);
    EXPECT_EQ(Money(5).multiply(4).value(), 20);
    EXPECT_THROW(Money(max).add(Money(1)), std::overflow_error);
    EXPECT_THROW(Money(0).subtract(Money(1)), std::underflow_error);
    EXPECT_THROW(Quantity(max).multiply(2), std::overflow_error);
    EXPECT_THROW(Money(1).multiply(-1), std::invalid_argument);
}

TEST(EconomyTypesTest, RatesUseCheckedIntegerMultiplicationAndFloor) {
    EXPECT_EQ(Rate(3, 4).applyFloor(Money(10)).value(), 7);
    EXPECT_THROW(Rate(-1, 1), std::invalid_argument);
    EXPECT_THROW(Rate(1, 0), std::invalid_argument);
    EXPECT_THROW(Rate(2, 3).applyFloor(Money(std::numeric_limits<std::int64_t>::max())),
                 std::overflow_error);
}

TEST(EconomyTypesTest, GameTimeUsesOnlySimulatedDaysAndPhases) {
    EXPECT_TRUE(GameTime(0, 0, 0) < GameTime(1, 1, 0));
    EXPECT_TRUE(GameTime(1, 1, 2) < GameTime(1, 2, 0));
    EXPECT_EQ(GameTime(1, 12, 1), GameTime(1, 12, 1));
    EXPECT_THROW(GameTime(0, 1, 0), std::invalid_argument);
    EXPECT_THROW(GameTime(1, 0, 0), std::invalid_argument);
    EXPECT_THROW(GameTime(1, 13, 0), std::invalid_argument);
    EXPECT_THROW(GameTime(1, 256, 0), std::invalid_argument);
}

TEST(EconomyTypesTest, GameTimeSequencerIsDeterministicAcrossPhasesAndDays) {
    const auto run = [] {
        GameTimeSequencer sequencer;
        return std::vector<GameTime>{sequencer.next(1, 1), sequencer.next(1, 1),
                                     sequencer.next(1, 8), sequencer.next(2, 1)};
    };
    const auto first = run();
    const auto second = run();
    ASSERT_EQ(first.size(), second.size());
    for (std::size_t i = 0; i < first.size(); ++i) EXPECT_EQ(first[i], second[i]);
    EXPECT_EQ(first[0], GameTime(1, 1, 1));
    EXPECT_EQ(first[1], GameTime(1, 1, 2));
    EXPECT_EQ(first[2], GameTime(1, 8, 3));
    EXPECT_EQ(first[3], GameTime(2, 1, 1));
}

TEST(EconomyTypesTest, GameTimeSequencerRejectsInvalidOrderWithoutAdvancing) {
    GameTimeSequencer sequencer(GameTime(3, 4, 7));
    EXPECT_THROW(sequencer.next(3, 3), std::invalid_argument);
    EXPECT_THROW(sequencer.next(2, 12), std::invalid_argument);
    EXPECT_THROW(sequencer.next(3, 13), std::invalid_argument);
    ASSERT_TRUE(sequencer.last().has_value());
    EXPECT_EQ(*sequencer.last(), GameTime(3, 4, 7));
    EXPECT_EQ(sequencer.next(3, 4), GameTime(3, 4, 8));
}

TEST(EconomyTypesTest, GameTimeSequencerRejectsSequenceOverflowWithoutAdvancing) {
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    GameTimeSequencer sequencer(GameTime(1, 12, static_cast<std::uint64_t>(max)));
    EXPECT_THROW(sequencer.next(1, 12), std::invalid_argument);
    ASSERT_TRUE(sequencer.last().has_value());
    EXPECT_EQ(*sequencer.last(), GameTime(1, 12, static_cast<std::uint64_t>(max)));
    EXPECT_EQ(sequencer.next(2, 1), GameTime(2, 1, 1));
}

TEST(EconomyTypesTest, InvalidFirstTimeDoesNotCreateCheckpoint) {
    const auto max_day = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    const std::vector<std::pair<std::uint64_t, unsigned int>> invalid_times = {
        {0, 0}, {0, 1}, {1, 0}, {1, 13}, {1, 256}, {max_day + 1, 1}
    };
    for (const auto& invalid : invalid_times) {
        SCOPED_TRACE(::testing::Message() << "day=" << invalid.first << " phase=" << invalid.second);
        GameTimeSequencer sequencer;
        EXPECT_FALSE(sequencer.last().has_value());
        EXPECT_THROW(sequencer.next(invalid.first, invalid.second), std::invalid_argument);
        EXPECT_FALSE(sequencer.last().has_value());
        EXPECT_EQ(sequencer.next(max_day, 12), GameTime(max_day, 12, 1));
        ASSERT_TRUE(sequencer.last().has_value());
        EXPECT_EQ(*sequencer.last(), GameTime(max_day, 12, 1));
    }
}

TEST(EconomyTypesTest, PhaseIsValidatedBeforeNarrowing) {
    const std::uint64_t wrapped_phase = (std::uint64_t{1} << 32) + 1;
    EXPECT_THROW(GameTime(1, wrapped_phase, 1), std::invalid_argument);
    GameTimeSequencer clock;
    EXPECT_THROW(clock.next(1, wrapped_phase), std::invalid_argument);
    EXPECT_FALSE(clock.last().has_value());
}
