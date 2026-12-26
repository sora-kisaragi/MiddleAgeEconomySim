#pragma once

#include "circulation/settings.h"
#include "market/quote.h"

#include <tuple>

namespace economy::circulation {

// Cumulative quantities for one seller and the original purchase intent.
// Retries share the IntentId. Revisions replace earlier cumulative snapshots.
struct DemandOutcome {
    IntentId origin;
    std::uint64_t revision;
    Quantity sold;
    Quantity affordable_unfilled;
};

struct DemandDay {
    std::uint64_t day;
    std::vector<DemandOutcome> outcomes;
};

struct Forecast {
    Quantity units;
    std::int64_t days;
};

// Callers supply the complete suffix of observed days, including zero and idle
// days. A new producer with no committed observations uses its initial forecast.
inline bool validPlanCounter(std::uint64_t value) noexcept {
    return value > 0 && value <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
}

inline Forecast forecastDemand(std::uint64_t day, const std::vector<DemandDay>& history,
                               Quantity initial) {
    if (!validPlanCounter(day)) throw std::invalid_argument("forecast day outside game time");
    if (history.empty()) return {initial, 1};
    const auto count = std::min<std::size_t>(7, history.size());
    if (count >= day) throw std::invalid_argument("forecast contains uncommitted day");
    Quantity total(0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& sample = history[history.size() - count + i];
        if (sample.day != day - count + i) {
            throw std::invalid_argument("forecast days must be consecutive and committed");
        }
        std::map<std::pair<IntentId, std::uint64_t>, DemandOutcome> snapshots;
        for (const auto& row : sample.outcomes) {
            if (!validPlanCounter(row.revision)) throw std::invalid_argument("invalid demand observation revision");
            const auto [it, inserted] = snapshots.emplace(std::make_pair(row.origin, row.revision), row);
            if (!inserted && (!(it->second.sold == row.sold) ||
                              !(it->second.affordable_unfilled == row.affordable_unfilled))) {
                throw std::invalid_argument("different demand values for the same revision");
            }
        }
        std::optional<IntentId> counted;
        for (auto it = snapshots.rbegin(); it != snapshots.rend(); ++it) {
            const auto& row = it->second;
            if (counted == row.origin) continue;
            total = total.add(row.sold).add(row.affordable_unfilled);
            counted = row.origin;
        }
    }
    return {total, static_cast<std::int64_t>(count)};
}

struct MaterialOffer {
    Quote quote;
    Quantity available;
};

struct MaterialOrder {
    QuoteId quote;
    ProductId product;
    Quantity quantity;
    Money payment;
};

struct PriceLimits {
    Money today;
    Money minimum;
    Money maximum;
    std::optional<Money> fixed = std::nullopt;
    std::int64_t margin_bps = 0;
    std::int64_t change_bps = 0;
    std::int64_t stock_pressure_bps = 0;
    std::int64_t max_pressure_bps = 0;
};

struct PlanningFacts {
    ActorId business;
    std::uint64_t day;
    std::uint64_t plan_version;
    Money available_cash;
    Quantity saleable_stock;
    Quantity initial_forecast;
    std::vector<DemandDay> history;
    std::map<ProductId, Quantity> owned_material;
    std::map<ProductId, Money> owned_unit_estimate;
    std::vector<MaterialOffer> offers;
    Quantity available_tool_batches{0};
    Money estimated_wear_per_batch{0};
    Money tool_budget_ceiling{0};
    Money stock_purchase_ceiling{0};
    Money reserve_ceiling{0};
    Money initial_unit_estimate{0};
    std::optional<Money> last_unit_estimate = std::nullopt;
    std::optional<PriceLimits> price = std::nullopt;
    std::optional<Quantity> maximum_batches = std::nullopt;
};

struct BusinessBudget {
    Money wages{0};
    Money materials{0};
    Money tools{0};
    Money purchase_stock{0};
    Money reserve{0};

    Money total() const { return wages.add(materials).add(tools).add(purchase_stock).add(reserve); }
};

struct BusinessPlan {
    ActorId business;
    std::uint64_t day;
    std::uint64_t version;
    std::string recipe;
    Forecast demand;
    Quantity stock_target;
    Quantity target_batches;
    Quantity planned_batches;
    Quantity jobs;
    std::map<ProductId, Quantity> required_material;
    std::vector<MaterialOrder> material_orders;
    BusinessBudget budget;
    Money forecast_unit_cost;
    std::optional<Money> tomorrow_quote;
};

namespace detail {

inline std::int64_t ceilDivision(std::int64_t value, std::int64_t divisor) {
    return value / divisor + (value % divisor != 0);
}

inline Quantity stockTarget(Forecast demand, std::int64_t stock_days) {
    const auto remainder = demand.units.value() % demand.days;
    const auto whole = checkedMultiply(demand.units.value() / demand.days, stock_days);
    const auto partial = checkedScaleDown(stock_days, remainder, demand.days);
    const bool fractional = ((stock_days % demand.days) * remainder) % demand.days != 0;
    return Quantity(checkedAdd(checkedAdd(whole, partial), fractional ? 1 : 0));
}

inline std::int64_t pressureMagnitude(std::int64_t difference, std::int64_t denominator,
                                      std::int64_t coefficient, std::int64_t limit, bool round_up) {
    if (coefficient == 0) return 0;
    const auto whole_factor = difference / denominator;
    if (whole_factor > limit / coefficient) return limit;
    const auto whole = whole_factor * coefficient;
    const auto remainder = difference % denominator;
    const auto partial = round_up
        ? coefficient - checkedScaleDown(coefficient, denominator - remainder, denominator)
        : checkedScaleDown(coefficient, remainder, denominator);
    return whole + std::min(partial, limit - whole);
}

inline Money nextPrice(Money cost, Quantity target, Quantity stock, const PriceLimits& p) {
    constexpr std::int64_t basis = 10000;
    require(p.today.value() > 0 && p.minimum.value() > 0 && p.minimum.value() <= p.maximum.value() &&
            p.margin_bps >= 0 && p.change_bps >= 0 && p.change_bps <= basis &&
            p.stock_pressure_bps >= 0 && p.max_pressure_bps >= 0, "invalid price constraints");
    const auto markup = checkedAdd(basis, p.margin_bps);
    require(p.max_pressure_bps < markup, "price pressure could make the multiplier nonpositive");
    if (p.fixed) {
        require(p.fixed->value() >= p.minimum.value() && p.fixed->value() <= p.maximum.value(),
                "fixed price is outside bounds");
        return *p.fixed;
    }
    const bool surplus = stock.value() > target.value();
    const auto difference = surplus ? stock.value() - target.value() : target.value() - stock.value();
    const auto correction = pressureMagnitude(difference, std::max<std::int64_t>(1, target.value()),
                                               p.stock_pressure_bps, p.max_pressure_bps, surplus);
    const auto ratio = surplus ? markup - correction : checkedAdd(markup, correction);
    const auto whole_ratio = ratio / basis;
    const auto fraction = checkedScaleDown(cost.value(), ratio % basis, basis);
    constexpr auto max_price = std::numeric_limits<std::int64_t>::max();
    // When the ideal is greater than every representable price, only its
    // direction relative to today's price can affect the bounded result.
    const auto ideal = whole_ratio && cost.value() > (max_price - fraction) / whole_ratio
        ? max_price : cost.value() * whole_ratio + fraction;
    const auto step = std::max<std::int64_t>(1, checkedScaleDown(p.today.value(), p.change_bps, basis));
    const auto current = p.today.value();
    const auto bounded = current + std::clamp(ideal - current, -step, step);
    return Money(std::clamp(bounded, p.minimum.value(), p.maximum.value()));
}

inline Money takeBudget(Money& left, Money ceiling) {
    const Money result(std::min(left.value(), ceiling.value()));
    left = left.subtract(result);
    return result;
}

struct RequiredSpending {
    Quantity jobs{0};
    Money wages{0};
    Money materials{0};
    std::map<ProductId, Quantity> required;
    std::vector<MaterialOrder> orders;
};

inline std::optional<RequiredSpending> materialBatches(
    std::int64_t batches, const Recipe& recipe, const std::map<ProductId, Quantity>& owned_material,
    const std::vector<MaterialOffer>& offers, Money left) {
    RequiredSpending result;
    if (!batches) return result;
    for (const auto& [product, per_batch] : recipe.inputs) {
        const auto units = checkedMultiply(batches, per_batch);
        result.required.emplace(product, Quantity(units));
        const auto stored = owned_material.find(product);
        auto need = units - (stored == owned_material.end() ? 0 : std::min(units, stored->second.value()));
        for (const auto& offer : offers) {
            if (!need || offer.quote.product != product) continue;
            const auto take = std::min(need, offer.available.value());
            if (!take) continue;
            const auto price = offer.quote.unit_price.value();
            if (take > left.value() / price) return {};
            const Money paid(checkedMultiply(price, take));
            result.materials = result.materials.add(paid);
            left = left.subtract(paid);
            result.orders.push_back({offer.quote.id, product, Quantity(take), paid});
            need -= take;
        }
        if (need) return {};
    }
    return result;
}

inline std::optional<RequiredSpending> costBatches(
        std::int64_t batches, const Recipe& recipe, const Producer& producer,
        const PlanningFacts& input, const std::vector<MaterialOffer>& offers) {
    const auto assisted = std::min(batches, input.available_tool_batches.value());
    const auto labor = checkedAdd(checkedMultiply(batches - assisted, recipe.labor_without_tool),
                                  checkedMultiply(assisted, recipe.labor_with_tool));
    if (labor > producer.max_slots || labor > input.available_cash.value() / producer.wage_per_slot) return {};
    const auto wages = Money(checkedMultiply(labor, producer.wage_per_slot));
    auto result = materialBatches(batches, recipe, input.owned_material, offers, input.available_cash.subtract(wages));
    if (result) {
        result->jobs = Quantity(labor);
        result->wages = wages;
    }
    return result;
}


inline std::vector<MaterialOffer> eligibleOffers(const ValidatedSettings& settings, const Producer& producer,
                                                 const PlanningFacts& input, bool reverse_equal_priority = false) {
    const auto& s = settings.values();
    std::set<QuoteId> seen;
    std::set<std::pair<ActorId, ProductId>> source;
    std::vector<MaterialOffer> offers;
    for (const auto& offer : input.offers) {
        const auto& q = offer.quote;
        require(seen.insert(q.id).second && q.unit_price.value() > 0 &&
                validPlanCounter(q.day) && validPlanCounter(q.price_version),
                "invalid or duplicate material quote");
        if (q.day != input.day || q.seller == input.business || q.channel != TradeChannel::ProducerInput) continue;
        const auto routes = producer.procurement.find(q.product);
        if (routes == producer.procurement.end()) continue;
        const auto production = s.producers.find(q.seller);
        if (production != s.producers.end() &&
            s.recipes.at(production->second.recipe).output != q.product) continue;
        const bool merchant = s.merchants.count(q.seller) != 0;
        if (!merchant && production == s.producers.end()) continue;
        if (!routes->second.count(merchant ? ProcurementRoute::Merchant : ProcurementRoute::Producer)) continue;
        require(source.emplace(q.seller, q.product).second, "material inventory counted by multiple quotes");
        offers.push_back(offer);
    }
    std::sort(offers.begin(), offers.end(), [](const MaterialOffer& a, const MaterialOffer& b) {
        if (!(a.quote.unit_price == b.quote.unit_price)) return a.quote.unit_price.value() < b.quote.unit_price.value();
        return a.quote.id < b.quote.id;
    });
    if (reverse_equal_priority) {
        // Reverse within equivalent offers, without moving other products,
        // price levels, quote versions or procurement routes.
        std::map<std::tuple<ProductId, std::int64_t, std::uint64_t, bool>, std::vector<std::size_t>> groups;
        for (std::size_t i = 0; i < offers.size(); ++i) {
            const auto& q = offers[i].quote;
            if (q.product == s.products.tools) continue;
            groups[{q.product, q.unit_price.value(), q.price_version, s.merchants.count(q.seller) != 0}].push_back(i);
        }
        for (const auto& [key, positions] : groups) {
            for (std::size_t i = 0; i < positions.size() / 2; ++i) {
                std::swap(offers[positions[i]], offers[positions[positions.size() - 1 - i]]);
            }
        }
    }
    return offers;
}

} // namespace detail

inline BusinessPlan planProduction(const ValidatedSettings& settings, const PlanningFacts& input) {
    const auto& s = settings.values();
    detail::require(validPlanCounter(input.day) && validPlanCounter(input.plan_version) &&
                    s.producers.count(input.business),
                    "production plan needs the current date, version and registered producer");
    const auto& producer = s.producers.at(input.business);
    const auto& recipe = s.recipes.at(producer.recipe);
    const auto forecast = forecastDemand(input.day, input.history, input.initial_forecast);
    const auto target = detail::stockTarget(forecast, producer.target_stock_days);
    const auto shortage = std::max<std::int64_t>(0, target.value() - input.saleable_stock.value());
    const auto cap = std::min(producer.max_daily_batches,
        input.maximum_batches.value_or(Quantity(producer.max_daily_batches)).value());
    const auto wanted = std::min(cap, detail::ceilDivision(shortage, recipe.units_per_batch));
    const auto offers = detail::eligibleOffers(settings, producer, input);
    std::int64_t low = 0, high = wanted;
    while (low < high) {
        const auto middle = low + (high - low) / 2 + 1;
        if (detail::costBatches(middle, recipe, producer, input, offers)) low = middle;
        else high = middle - 1;
    }
    auto cost = *detail::costBatches(low, recipe, producer, input, offers);
    BusinessBudget budget;
    budget.wages = cost.wages;
    budget.materials = cost.materials;
    auto left = input.available_cash.subtract(budget.wages).subtract(budget.materials);
    budget.tools = detail::takeBudget(left, input.tool_budget_ceiling);
    budget.purchase_stock = detail::takeBudget(left, input.stock_purchase_ceiling);
    budget.reserve = detail::takeBudget(left, input.reserve_ceiling);
    auto unit = input.last_unit_estimate.value_or(input.initial_unit_estimate);
    if (low > 0) {
        auto estimated = budget.wages.add(budget.materials).add(
            input.estimated_wear_per_batch.multiply(std::min(low, input.available_tool_batches.value())));
        for (const auto& [product, required] : cost.required) {
            const auto held = input.owned_material.find(product);
            if (held == input.owned_material.end()) continue;
            const auto used = std::min(required.value(), held->second.value());
            if (!used) continue;
            const auto estimate = input.owned_unit_estimate.find(product);
            detail::require(estimate != input.owned_unit_estimate.end(),
                            "owned materials require a unit cost estimate");
            estimated = estimated.add(estimate->second.multiply(used));
        }
        unit = Money(detail::ceilDivision(estimated.value(), checkedMultiply(low, recipe.units_per_batch)));
    }
    std::optional<Money> quote;
    if (input.price) quote = detail::nextPrice(unit, target, input.saleable_stock, *input.price);
    return {input.business, input.day, input.plan_version, producer.recipe, forecast, target,
            Quantity(wanted), Quantity(low), cost.jobs, std::move(cost.required),
            std::move(cost.orders), budget, unit, quote};
}

// Used before distributions. Run the same planner with closing cash to
// re-evaluate its budgets after the final cash changes at day end.
inline Money operatingReserve(const BusinessPlan& forecast, Money actual_cash) {
    return Money(std::min(forecast.budget.total().value(), actual_cash.value()));
}

} // namespace economy::circulation
