#pragma once

#include "circulation/fixture.h"
#include "decision/merchant_policy.h"

namespace economy::circulation {

struct StandardVillagePolicy {
    std::map<ActorId, Quantity> opening_demand;
    std::map<ActorId, std::set<ActorId>> opening_jobs;
    std::vector<ToolRecord> opening_tools;
    std::int64_t government_budget;
    Money household_support;
    std::size_t household_topup_count;
    std::uint64_t first_support_recipient;
    std::int64_t loan_basis_points;
    std::int64_t loan_grace_days;
    Money loan_limit;
    Money minimum_retail_price;
    Money maximum_retail_price;
    MerchantPreferenceRanges merchant_preferences;
    std::size_t order_limit;
    std::size_t employment_search_limit;
    std::size_t meal_limit;
    std::string input_hash;
};

struct StandardVillageInput {
    FourPersonFixture fixture;
    StandardVillagePolicy policy;
};

StandardVillageInput loadStandardVillage(const std::filesystem::path& path, std::uint64_t seed,
                                         std::vector<PersonalityDraw>* personality_draws = nullptr);

} // namespace economy::circulation
