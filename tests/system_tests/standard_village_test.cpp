#include <gtest/gtest.h>

#include "circulation/configured_village.h"
#include "circulation/standard_fixture.h"

namespace economy::circulation {
namespace {

const auto candidate = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
    / "validation/village-v1/baseline-candidate-e.json";

TEST(StandardVillageCalibration, BuildsSeparatePopulationFirmsStoresAndOpeningAssets) {
    const auto input = loadStandardVillage(candidate, 1001);
    const auto& fixture = input.fixture;
    const auto& registry = fixture.registry;
    const auto& settings = fixture.settings.values();
    EXPECT_EQ(registry.actorCount(), 114U);
    EXPECT_EQ(registry.population(), 100U);
    EXPECT_EQ(settings.producers.size(), 10U);
    EXPECT_EQ(settings.merchants.size(), 2U);
    EXPECT_EQ(fixture.opening_cash.size(), 114U);
    EXPECT_EQ(fixture.cash_total, Money(150000));
    EXPECT_EQ(fixture.settings.totalNeed(), Quantity(200));
    EXPECT_EQ(input.policy.employment_search_limit, 128U);
    EXPECT_EQ(input.policy.opening_tools.size(), 10U);
    EXPECT_EQ(input.policy.opening_jobs.size(), 100U);

    std::set<ActorId> owners;
    std::set<StoreId> stores;
    for (const auto& [worker, employers] : input.policy.opening_jobs) {
        EXPECT_LE(worker.value(), 100U);
        ASSERT_EQ(employers.size(), 1U);
        const auto employer = *employers.begin();
        EXPECT_EQ(registry.actor(employer).kind, ActorKind::Business);
        EXPECT_NE(registry.accountFor(worker).id, registry.accountFor(employer).id);
    }
    for (const auto& [key, listing] : fixture.quotes) {
        const auto owner = registry.actor(listing.seller).owner_person_id;
        ASSERT_TRUE(owner);
        EXPECT_LE(owner->value(), 12U);
        EXPECT_TRUE(owners.insert(*owner).second);
        if (listing.store) EXPECT_TRUE(stores.insert(*listing.store).second);
    }
    EXPECT_EQ(owners.size(), 12U);
    EXPECT_EQ(stores.size(), 2U);
    std::set<ToolId> tools;
    for (const auto& tool : input.policy.opening_tools) {
        EXPECT_TRUE(tools.insert(tool.id).second);
        EXPECT_TRUE(settings.producers.count(tool.owner));
        EXPECT_EQ(tool.remaining_durability, Quantity(20));
        EXPECT_EQ(tool.book_value, Money(15));
    }
}

TEST(StandardVillageCalibration, KeepsOpeningConfigurationHashSeparateFromSeed) {
    auto first = loadStandardVillage(candidate, 1001);
    auto second = loadStandardVillage(candidate, 1002);
    EXPECT_EQ(first.policy.input_hash, second.policy.input_hash);
    EXPECT_NE(first.fixture.settings.values().seed, second.fixture.settings.values().seed);
    EXPECT_EQ(first.fixture.opening_cash, second.fixture.opening_cash);
    EXPECT_EQ(first.policy.opening_jobs, second.policy.opening_jobs);
    EXPECT_THROW(loadStandardVillage(candidate.parent_path() / "absent.json", 1001), std::invalid_argument);
}

TEST(StandardVillageCalibration, FreezesTheDeclaredRecipientsAndPublicBudget) {
    const auto input = candidate.parent_path() / "baseline-candidate-g.json";
    const ConfiguredVillage village(loadStandardVillage(input, 1001));
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    village.initialize(people, businesses, government, lender, market);
    EXPECT_EQ(village.fixture().fiscal.tax_basis_points, 7000);
    EXPECT_EQ(government.daily_budget, 780);
    ASSERT_EQ(government.spending_requests.size(), 92U);
    Money total(0);
    for (const auto& request : government.spending_requests) {
        EXPECT_GE(request.recipient.value(), 9U);
        EXPECT_EQ(request.kind, SpendingKind::LifeSupport);
        EXPECT_EQ(request.amount, Money(request.recipient.value() >= 69 ? 9 : 8));
        total = total.add(request.amount);
    }
    EXPECT_EQ(total, Money(768));
}

} // namespace
} // namespace economy::circulation
