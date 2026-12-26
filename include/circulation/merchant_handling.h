#pragma once

#include "decision/merchant_policy.h"

namespace economy::circulation {

std::map<ActorId, Quantity> merchantHandlingRules(const ValidatedSettings& settings);

struct WholesaleListing {
    ActorId seller;
    ProductId product;
    Money price;
    std::uint64_t version;
};

struct MerchantDailyPlan {
    std::vector<MerchantProductFacts> products;
    Money tomorrow_reserve;
    Money repayment_reserve;
    std::map<ProductId, Quantity> confirmed_target{};
    std::optional<Money> confirmed_stock_budget{};
};

struct MerchantRestockLimits {
    Quantity handling;
    Quantity target;
    Quantity desired;
    Money usable_budget;
    std::int64_t margin_bps;
};

struct MerchantRestockResult {
    std::map<ProductId, Quantity> secured{};
    Money spending{0};
    std::size_t orders = 0;
    Quantity capacity_reserved_for_sales{0};
    std::map<ProductId, MerchantRestockLimits> observed_limits{};
};

struct MerchantRestockCycle {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    MerchantPreferenceRanges preferences;
    std::size_t maximum_orders_per_business;
    std::vector<WholesaleListing> wholesale;
    std::map<ActorId, MerchantDailyPlan> merchants;
    std::map<ActorId, MerchantRestockResult> results{};
    bool observe_limits = false;
};

} // namespace economy::circulation
