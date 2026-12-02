#include "circulation/configured_village.h"
#include "core/runtime_goods.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

struct ObservedVillageDay {
    Quantity wheat;
    Quantity wheat_batch_limit;
    Quantity food;
    Quantity needed;
    Money cash;
    bool impaired;
};

std::vector<ObservedVillageDay> runExercise(VillageExercise exercise) {
    ConfiguredVillage village(Money(25), Money(1000), exercise);
    const auto& fixture = village.fixture();
    const auto farm = fixture.registry.actorByKey("farm").id;
    auto goods = std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(),
        fixture.product_labels, fixture.opening_cash, fixture.fiscal);
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    village.initialize(people, businesses, government, lender, market);
    village.install(*goods);
    government.runtime_goods = lender.runtime_goods = goods;
    for (auto& person : people) person.runtime_goods = goods;
    for (auto& business : businesses) business.runtime_goods = goods;
    market.bindGoods(goods);
    std::vector<TradeRoute> routes;
    std::vector<ObservedVillageDay> result;
    for (std::uint64_t day = 1; day <= 65; ++day) {
        goods->beginDay(day);
        auto cycles = village.prepare(day, *goods);
        auto stages = cycles.stages();
        stages.funding = [&] { village.fund(day, *goods, lender); };
        stages.distribution = [&] { village.distribute(day, *goods); };
        if (!simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(stages))) {
            throw std::runtime_error("configured crisis did not complete");
        }
        village.close(cycles, *goods, market);
        goods->commitDay(day);
        const auto& closing = goods->ledger().lastCommittedData();
        Quantity food(0), needed(0);
        for (const auto& [person, state] : closing.life) {
            food = food.add(state.fulfilled);
            needed = needed.add(state.need);
        }
        result.push_back({cycles.primary.produced.at(farm).output, village.wheatCapacity(day), food, needed, Money(goods->totalCash()),
            closing.economy->village_impaired});
        EXPECT_TRUE(goods->audit()) << "day " << day;
    }
    return result;
}

TEST(VillageCrisisTest, TimedWheatCapacityShockUsesTheSameLedgersAndWorkforceAsTheControl) {
    const auto control = runExercise(VillageExercise::Control);
    const auto shock = runExercise(VillageExercise::WheatShock);
    ASSERT_EQ(control.size(), 65u);
    ASSERT_EQ(shock.size(), control.size());
    Quantity before_wheat(0), after_wheat(0);
    for (std::size_t row = 0; row < control.size(); ++row) {
        const auto day = row + 1;
        EXPECT_EQ(control[row].cash, Money(4100));
        EXPECT_EQ(control[row].wheat_batch_limit, Quantity(2));
        EXPECT_EQ(shock[row].wheat_batch_limit, Quantity(day >= 31 && day <= 60 ? 1 : 2));
        EXPECT_EQ(shock[row].cash, control[row].cash);
        EXPECT_EQ(shock[row].needed, control[row].needed);
        EXPECT_LE(shock[row].food.value(), shock[row].needed.value());
        if (day < 31) {
            EXPECT_EQ(shock[row].wheat, control[row].wheat);
            EXPECT_EQ(shock[row].food, control[row].food);
        }
        if (day >= 31 && day <= 60) {
            EXPECT_LE(shock[row].wheat.value(), 2);
            before_wheat = before_wheat.add(control[row].wheat);
            after_wheat = after_wheat.add(shock[row].wheat);
        }
    }
    EXPECT_EQ(before_wheat, Quantity(120));
    EXPECT_EQ(after_wheat, Quantity(60));
    EXPECT_EQ(shock.at(59).food, Quantity(4));
    EXPECT_EQ(shock.at(60).food, Quantity(4));
    EXPECT_EQ(control.at(64).food, Quantity(8));
    EXPECT_FALSE(shock.at(64).impaired);  // Exactly 50%, above the failure condition.

}

} // namespace
