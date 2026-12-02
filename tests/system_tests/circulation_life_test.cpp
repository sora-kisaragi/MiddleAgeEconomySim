#include "circulation/fixture.h"
#include "circulation/life.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

TEST(CirculationLifeTest, ActualFoodSelectsNextCapacityWithoutChangingToday) {
    const auto fixture = fourPersonFixture();
    const auto person = fixture.registry.actorByKey("p0").id;
    const auto state = LifeState::fromSettings(fixture.settings, person);
    const auto& products = fixture.settings.values().products;
    const auto no_food = state.completeDay({});
    const auto little_food = state.completeDay({{products.wheat, Quantity(1)}});
    const auto enough_food = state.completeDay({{products.bread, Quantity(1)}});
    EXPECT_EQ(state.needs().food_required, Quantity(2));
    EXPECT_EQ(state.day(), 1U);
    for (const auto& record : {no_food.record, little_food.record, enough_food.record}) {
        EXPECT_EQ(record.capacity_today, Quantity(8));
        EXPECT_EQ(record.person, person);
        EXPECT_EQ(record.day, 1U);
    }
    EXPECT_EQ(no_food.next.needs().labor_capacity, Quantity(4));
    EXPECT_EQ(little_food.next.needs().labor_capacity, Quantity(6));
    EXPECT_EQ(enough_food.next.needs().labor_capacity, Quantity(8));
    EXPECT_EQ(no_food.record.shortage, Quantity(2));
    EXPECT_EQ(little_food.record.shortage, Quantity(1));
    EXPECT_EQ(enough_food.record.shortage, Quantity(0));
}

TEST(CirculationLifeTest, FastingAndShortageResetSeparatelyWithoutRemovingPerson) {
    const auto fixture = fourPersonFixture();
    const auto person = fixture.registry.actorByKey("p0").id;
    const auto& products = fixture.settings.values().products;
    const auto state = LifeState::fromSettings(lifeBoundaryFixture(fixture, Quantity(0)), person);
    const auto fasting = state.completeDay({{products.wood, Quantity(8)}, {products.tools, Quantity(9)}});
    EXPECT_EQ(fasting.record.capacity_today, Quantity(4));
    EXPECT_EQ(fasting.record.consumed_food, Quantity(0));
    EXPECT_EQ(fasting.record.shortage_days, 2);
    EXPECT_EQ(fasting.record.fasting_days, 2);
    const auto partial = fasting.next.completeDay({{products.wheat, Quantity(1)}});
    EXPECT_EQ(partial.record.shortage_days, 3);
    EXPECT_EQ(partial.record.fasting_days, 0);
    const auto recovery = partial.next.completeDay({{products.bread, Quantity(1)}});
    EXPECT_EQ(recovery.record.shortage_days, 0);
    EXPECT_EQ(recovery.record.fasting_days, 0);
    EXPECT_EQ(recovery.next.person(), person);
    EXPECT_EQ(recovery.next.day(), 4U);
    EXPECT_EQ(fixture.registry.population(), 4U);
}

TEST(CirculationLifeTest, OverconsumptionIsRecordedButNotCarriedAndTotalsUsePersonDays) {
    const auto fixture = fourPersonFixture();
    const auto first = fixture.registry.actorByKey("p0").id;
    const auto second = fixture.registry.actorByKey("p1").id;
    const auto& products = fixture.settings.values().products;
    auto config = fixture.settings.values();
    config.life.at(second).need = 3;
    config.day_zero.at(second).fulfilled = 3;
    const auto settings = validateSettings(fixture.registry, config);
    const auto full = LifeState::fromSettings(settings, first).completeDay({{products.bread, Quantity(3)}});
    const auto hungry = full.next.completeDay({});
    const auto other = LifeState::fromSettings(settings, second).completeDay({{products.wheat, Quantity(1)}});
    EXPECT_EQ(full.record.consumed_food, Quantity(6));
    EXPECT_EQ(full.record.fulfilled, Quantity(2));
    EXPECT_EQ(hungry.record.fulfilled, Quantity(0));
    EXPECT_EQ(hungry.record.capacity_today, Quantity(8));
    EXPECT_EQ(hungry.record.capacity_next_day, Quantity(4));
    const std::vector<PersonDayState> period{full.record, hungry.record, other.record};
    const auto village = summarizeFood(period);
    const auto individual = summarizeFood(period, first);
    EXPECT_EQ(village.fulfilled, Quantity(3));
    EXPECT_EQ(village.required, Quantity(7));
    EXPECT_EQ(individual.fulfilled, Quantity(2));
    EXPECT_EQ(individual.required, Quantity(4));
    EXPECT_EQ(summarizeFood({}).required, Quantity(0));
    EXPECT_THROW(summarizeFood({full.record, full.record}), std::invalid_argument);
    auto out_of_range = full.record;
    out_of_range.day = std::uint64_t{1} << 63;
    EXPECT_THROW(summarizeFood({out_of_range}), std::invalid_argument);
}

TEST(CirculationLifeTest, OverflowAndUnknownProductsLeaveOriginalStateAvailableForRetry) {
    const auto fixture = fourPersonFixture();
    const auto person = fixture.registry.actorByKey("p0").id;
    const auto& products = fixture.settings.values().products;
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    auto config = fixture.settings.values();
    config.day_zero.at(person) = DayZero{0, max, max};
    const auto state = LifeState::fromSettings(validateSettings(fixture.registry, config), person);
    EXPECT_THROW(state.completeDay({}), std::overflow_error);
    EXPECT_THROW(state.completeDay({{products.bread, Quantity(max)}}), std::overflow_error);
    EXPECT_THROW(state.completeDay({{products.wheat, Quantity(max)}, {products.bread, Quantity(1)}}),
                 std::overflow_error);
    EXPECT_THROW(state.completeDay({{ProductId(99), Quantity(1)}}), std::invalid_argument);
    EXPECT_EQ(state.day(), 1U);
    EXPECT_EQ(state.needs().labor_capacity, Quantity(4));
    EXPECT_EQ(state.completeDay({{products.bread, Quantity(1)}}).record.shortage_days, 0);
}
