#include <gtest/gtest.h>

#include "circulation/configured_village.h"
#include "circulation/standard_experiment.h"

namespace economy::circulation {
namespace {

const auto candidate = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
    / "validation/village-v1/baseline-candidate-e.json";

TEST(StandardExperiment, AppliesAndRestoresOnlyTheDatedWheatAndFoodInputs) {
    for (const auto condition : {VillageConditionId::Baseline, VillageConditionId::SupplyHalf,
                                 VillageConditionId::SupplyHigher, VillageConditionId::Combined,
                                 VillageConditionId::DemandHigher, VillageConditionId::PriceFloor,
                                 VillageConditionId::PriceFixed}) {
        const ConfiguredVillage village(loadStandardVillage(candidate, 1001), condition);
        const auto setup = village.goodsSetup();
        const auto registered = village.fixture().settings.values().producers;
        for (const auto& [actor, rule] : setup.primary_production) {
            if (rule.recipe != "grain") continue;
            const auto day30 = experimentWheatCapacity(condition, Quantity(13), 30);
            const auto day31 = experimentWheatCapacity(condition, Quantity(13), 31);
            const auto day60 = experimentWheatCapacity(condition, Quantity(13), 60);
            EXPECT_EQ(day30, Quantity(13));
            EXPECT_EQ(day60, day31);
            ASSERT_EQ(experimentWheatCapacity(condition, Quantity(13), 61), Quantity(13));
            const auto schedule = setup.production_windows.find(actor);
            ASSERT_EQ(schedule != setup.production_windows.end(), !(day31 == day30));
            if (schedule != setup.production_windows.end()) {
                EXPECT_EQ(schedule->second.at(30), day30);
                EXPECT_EQ(schedule->second.at(31), day31);
                EXPECT_EQ(schedule->second.at(60), day60);
                EXPECT_EQ(schedule->second.at(61), day30);
                EXPECT_GE(registered.at(actor).max_daily_batches, day31.value());
            }
        }
        ASSERT_EQ(setup.food_need_window.has_value(), changesFoodNeed(condition));
        if (setup.food_need_window) {
            EXPECT_EQ(setup.food_need_window->at(30), Quantity(2));
            EXPECT_EQ(setup.food_need_window->at(31), Quantity(3));
            EXPECT_EQ(setup.food_need_window->at(60), Quantity(3));
            EXPECT_EQ(setup.food_need_window->at(61), Quantity(2));
        }
    }
    EXPECT_EQ(experimentWheatCapacity(VillageConditionId::SupplyHalf, Quantity(13), 31), Quantity(6));
    EXPECT_EQ(experimentWheatCapacity(VillageConditionId::SupplyHigher, Quantity(13), 31), Quantity(19));
    EXPECT_EQ(experimentPriceFloor(Money(11)), Money(14));
}

TEST(StandardExperiment, MovesOpeningLiquidityOnlyBetweenEnterprisesAndLender) {
    const ConfiguredVillage base(loadStandardVillage(candidate, 1001));
    const ConfiguredVillage low(loadStandardVillage(candidate, 1001), VillageConditionId::LowLiquidity);
    Money before(0), after(0);
    for (const auto& [account, cash] : base.fixture().opening_cash) {
        before = before.add(cash);
        const auto effective = low.fixture().opening_cash.at(account);
        after = after.add(effective);
        const auto actor = base.fixture().registry.account(account).owner_actor_id;
        switch (base.fixture().registry.actor(actor).kind) {
            case ActorKind::Business: EXPECT_EQ(effective, Money(cash.value() / 5)); break;
            case ActorKind::Lender: EXPECT_EQ(effective, Money(53000)); break;
            default: EXPECT_EQ(effective, cash); break;
        }
    }
    EXPECT_EQ(before, after);
    EXPECT_EQ(base.goodsSetup().tools.size(), low.goodsSetup().tools.size());
    EXPECT_NE(base.goodsSetup().configuration_fingerprint, low.goodsSetup().configuration_fingerprint);
}

} // namespace
} // namespace economy::circulation
