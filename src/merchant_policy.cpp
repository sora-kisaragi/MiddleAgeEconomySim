#include "decision/merchant_policy.h"

#include <limits>
#include <tuple>

namespace economy {
namespace {

using Count = std::int64_t;
constexpr Count basis = 10000;

// Compare n/d by the integer quotients of their continued fractions. No
// cross-product can overflow when quantities or prices approach INT64_MAX.
int compareRates(Count a, Count b, Count c, Count d) {
    bool inverted = false;
    for (;;) {
        const auto left = a / b;
        const auto right = c / d;
        if (left != right) return (left < right) != inverted ? -1 : 1;
        a %= b;
        c %= d;
        if (!a || !c) {
            if (a == c) return 0;
            return (a < c) != inverted ? -1 : 1;
        }
        std::swap(a, b);
        std::swap(c, d);
        inverted = !inverted;
    }
}

Count coefficient(TraitRange range, Trait key, const Personality& personality) {
    return traitCoefficient(range.minimum, range.maximum, personality.get(key));
}

bool marginOK(Money retail, Money wholesale, Count bps) {
    return retail.value() >= wholesale.value() &&
        compareRates(retail.value() - wholesale.value(), wholesale.value(), bps, basis) >= 0;
}

std::vector<const ObservedQuote*> wholesaleOffers(const std::vector<ObservedQuote>& offers, ProductId product) {
    std::vector<const ObservedQuote*> matches;
    for (const auto& quote : offers) {
        if (quote.quote.product == product && quote.quote.channel == TradeChannel::Wholesale &&
            quote.available.value()) {
            if (!quote.quote.unit_price.value()) throw std::invalid_argument("wholesale quote needs a positive price");
            matches.push_back(&quote);
        }
    }
    std::sort(matches.begin(), matches.end(), [](const auto* a, const auto* b) {
        return std::make_tuple(a->quote.unit_price.value(), a->quote.seller, a->quote.id) <
               std::make_tuple(b->quote.unit_price.value(), b->quote.seller, b->quote.id);
    });
    return matches;
}

} // namespace

void validateMerchantPreferenceRanges(const MerchantPreferenceRanges& ranges) {
    const auto ordered = [](TraitRange bounds) {
        return bounds.minimum >= 0 && bounds.maximum >= bounds.minimum;
    };
    if (!ordered(ranges.inventory_days) || !ordered(ranges.margin_bps) ||
        !ordered(ranges.change_bps) || ranges.change_bps.maximum > basis) {
        throw std::invalid_argument("invalid merchant preference range");
    }
}

std::vector<MerchantProductPlan> planMerchantRestocking(ActorId merchant, std::uint64_t day,
    const std::vector<MerchantProductFacts>& products, const std::vector<ObservedQuote>& offers, Money cash,
    Money tomorrow_reserve, Money repayment_reserve, const MerchantPreferenceRanges& settings,
    const Personality& personality, MerchantBudgetOffers budget_offers,
    const std::map<ProductId, Quantity>& confirmed_targets) {
    std::set<ProductId> seen;
    std::vector<MerchantProductPlan> result;
    const auto inventory_days = coefficient(settings.inventory_days, Trait::InventoryPreference, personality);
    const auto margin = coefficient(settings.margin_bps, Trait::MarginPreference, personality);
    for (const auto& item : products) {
        if (!seen.insert(item.product).second || !item.price.today.value()) {
            throw std::invalid_argument("duplicate merchant product or invalid retail price");
        }
        const auto demand = circulation::forecastDemand(day, item.history, item.initial_forecast);
        const auto confirmed = confirmed_targets.find(item.product);
        const auto target = confirmed == confirmed_targets.end()
            ? circulation::detail::stockTarget(demand, inventory_days) : confirmed->second;
        const Quantity shortage(std::max<Count>(0, target.value() - item.stock.value()));
        result.push_back({item.product, demand, target, shortage, Money(0), item.price.today, margin});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        const auto difference = compareRates(a.shortage.value(), std::max<Count>(1, a.target.value()),
                                            b.shortage.value(), std::max<Count>(1, b.target.value()));
        return difference ? difference > 0 : a.product < b.product;
    });
    auto available_cash = std::max<Count>(0, cash.value() - tomorrow_reserve.value());
    available_cash = std::max<Count>(0, available_cash - repayment_reserve.value());
    for (auto& plan : result) {
        auto needed = plan.shortage.value();
        const auto before = available_cash;
        std::set<ActorId> counted;
        for (const auto* offer : wholesaleOffers(offers, plan.product)) {
            if (!needed || !available_cash) break;
            const auto& quote = offer->quote;
            if (quote.day != day || quote.seller == merchant ||
                (budget_offers == MerchantBudgetOffers::MeetsTargetMargin &&
                 !marginOK(plan.today_price, quote.unit_price, plan.target_margin_bps)) ||
                !counted.insert(quote.seller).second) continue;
            const auto price = quote.unit_price.value();
            const auto bought = std::min({needed, offer->available.value(), available_cash / price});
            available_cash -= bought * price;
            needed -= bought;
        }
        plan.restock_budget = Money(before - available_cash);
    }
    return result;
}

SetNextPriceAction planMerchantNextPrice(std::uint64_t today, const MerchantProductFacts& item,
    const MerchantPreferenceRanges& settings, const Personality& personality) {
    constexpr auto last_day = static_cast<std::uint64_t>(std::numeric_limits<Count>::max());
    if (today == 0 || today >= last_day || (!item.stock.value() && item.inventory_book.value())) {
        throw std::invalid_argument("invalid merchant closing price input");
    }
    const auto stock_days = coefficient(settings.inventory_days, Trait::InventoryPreference, personality);
    const auto target = circulation::detail::stockTarget(
        circulation::forecastDemand(today + 1, item.history, item.initial_forecast), stock_days);
    auto rules = item.price;
    rules.margin_bps = coefficient(settings.margin_bps, Trait::MarginPreference, personality);
    rules.change_bps = coefficient(settings.change_bps, Trait::PriceFlexibility, personality);
    const Money cost = item.stock.value() ? Money(item.inventory_book.value() / item.stock.value()) :
        item.latest_purchase_price.value_or(item.initial_cost);
    return {item.product, TradeChannel::Retail,
            circulation::detail::nextPrice(cost, target, item.stock, rules), today + 1};
}

std::vector<Candidate> merchantPurchaseCandidates(const MerchantProductPlan& plan, const Observation& observation,
                                                  std::size_t limit) {
    if (limit < 2 || limit > 256 || observation.objective.product != plan.product ||
        plan.target_margin_bps < 0 || !plan.today_price.value()) {
        throw std::invalid_argument("invalid merchant offer search");
    }
    const auto& objective = observation.objective;
    const Money available(std::min({plan.restock_budget.value(), observation.self.cash.value(),
        observation.constraints.max_amount.value(), objective.budget.subtract(objective.spent).value()}));
    std::vector<Candidate> candidates{{"pass", PassAction{"no-affordable-restock"}}};
    const auto& channels = observation.constraints.channels;
    if (std::find(channels.begin(), channels.end(), TradeChannel::Wholesale) == channels.end()) {
        candidates.front().action = PassAction{"wholesale-not-allowed"};
        return candidates;
    }
    if (!available.value() || !objective.remaining.value()) return candidates;
    if (!objective.intent) {
        if (!(objective.required == plan.target)) throw std::invalid_argument("merchant budget needs the original target");
        candidates.push_back({"restock-intent", SetPurchaseIntentAction{objective.purpose, {}, plan.product,
            plan.target, available}});
        return candidates;
    }
    const auto cap = std::min({objective.remaining.value(), objective.remaining_units.value(),
                               observation.constraints.max_quantity.value()});
    bool any_margin = false;
    for (const auto* offer : wholesaleOffers(observation.quotes, plan.product)) {
        const auto& quote = offer->quote;
        const auto max_units = std::min({cap, offer->available.value(), available.value() / quote.unit_price.value()});
        if (!max_units) continue;
        const bool meets_margin = marginOK(plan.today_price, quote.unit_price, plan.target_margin_bps);
        any_margin |= meets_margin;
        candidates.push_back({"restock-" + std::to_string(quote.id.value()),
            PlaceOrderAction{*objective.intent, quote.id, Quantity(max_units), quote.unit_price.multiply(max_units), false},
            {{"target_margin_met", SignedInteger(meets_margin ? 1 : 0)}}});
        if (candidates.size() == limit) break;
    }
    if (candidates.size() > 1 && !any_margin) candidates.front().action = PassAction{"margin-below-target"};
    return candidates;
}

DecisionResponse MerchantRestockPolicy::decide(const DecisionRequest& request) const {
    if (!request.details() || request.time().phase != 7 || request.actorId() == request.controllerPersonId() ||
        !request.controllerPersonId() || !request.details()->observation.objective.product) {
        throw std::invalid_argument("merchant restock policy requires a phase 7 business product request");
    }
    const Candidate* passed = nullptr;
    const Candidate* selected = nullptr;
    for (const auto& candidate : request.candidates()) {
        if (std::holds_alternative<PassAction>(candidate.action)) {
            if (!passed) passed = &candidate;
        } else if (!selected && std::holds_alternative<SetPurchaseIntentAction>(candidate.action)) {
            selected = &candidate;
        } else if (!selected && std::holds_alternative<PlaceOrderAction>(candidate.action)) {
            const auto flag = candidate.features.find("target_margin_met");
            if (flag != candidate.features.end()) {
                const auto* value = std::get_if<SignedInteger>(&flag->second);
                if (value && value->value() == 1) selected = &candidate;
            }
        }
    }
    if (!passed) throw std::logic_error("merchant decision requires a pass candidate");
    return {"decision.v1", request.decisionId(), request.inputHash(), (selected ? selected : passed)->id,
        selected ? ReasonCode::Restock : ReasonCode::NoAction};
}

} // namespace economy
