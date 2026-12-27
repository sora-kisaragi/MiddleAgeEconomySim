#pragma once

#include "circulation/production_plan.h"
#include "decision/work_finance.h"

namespace economy {

struct MerchantPreferenceRanges {
    TraitRange inventory_days;
    TraitRange margin_bps;
    TraitRange change_bps;
};

void validateMerchantPreferenceRanges(const MerchantPreferenceRanges& ranges);

struct MerchantProductFacts {
    ProductId product;
    Quantity initial_forecast;
    std::vector<circulation::DemandDay> history;
    Quantity stock;
    Money inventory_book;
    std::optional<Money> latest_purchase_price;
    Money initial_cost;
    circulation::PriceLimits price;
};

struct MerchantProductPlan {
    ProductId product;
    circulation::Forecast demand;
    Quantity target;
    Quantity shortage;
    Money restock_budget;
    Money today_price;
    std::int64_t target_margin_bps;
};

enum class MerchantBudgetOffers { VisibleWholesale, MeetsTargetMargin };

std::vector<MerchantProductPlan> planMerchantRestocking(ActorId merchant, std::uint64_t day,
    const std::vector<MerchantProductFacts>& products, const std::vector<ObservedQuote>& offers, Money cash,
    Money tomorrow_reserve, Money repayment_reserve, const MerchantPreferenceRanges& settings,
    const Personality& personality, MerchantBudgetOffers budget_offers = MerchantBudgetOffers::VisibleWholesale,
    const std::map<ProductId, Quantity>& confirmed_targets = {});

SetNextPriceAction planMerchantNextPrice(std::uint64_t today, const MerchantProductFacts& product,
    const MerchantPreferenceRanges& settings, const Personality& personality);

std::vector<Candidate> merchantPurchaseCandidates(const MerchantProductPlan& plan, const Observation& observation,
                                                  std::size_t limit);

class MerchantRestockPolicy final : public IDecisionPolicy {
public:
    DecisionResponse decide(const DecisionRequest& request) const override;
};

} // namespace economy
