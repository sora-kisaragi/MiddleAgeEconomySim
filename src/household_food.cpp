#include "decision/household_food.h"

#include <tuple>

namespace economy {
namespace {

using Count = std::int64_t;

struct Lot {
    QuoteId id;
    Money price;
    Count through;
    Count cost_through;
};

class PriceCurve {
public:
    PriceCurve(const Observation& observation, ProductId product, Count units, Count physical_limit, Count cash) : product_(product) {
        const auto& channels = observation.constraints.channels;
        if (std::find(channels.begin(), channels.end(), TradeChannel::Retail) == channels.end()) return;
        std::vector<const ObservedQuote*> quotes;
        for (const auto& quote : observation.quotes) {
            if (quote.quote.product == product && quote.quote.channel == TradeChannel::Retail && quote.available.value()) {
                if (!quote.quote.unit_price.value()) throw std::invalid_argument("food quote prices must be positive");
                quotes.push_back(&quote);
            }
        }
        std::sort(quotes.begin(), quotes.end(), [](const auto* a, const auto* b) {
            return std::make_tuple(a->quote.unit_price.value(), a->quote.seller, a->quote.id) <
                   std::make_tuple(b->quote.unit_price.value(), b->quote.seller, b->quote.id);
        });
        Count spent = 0;
        Count saleable = 0;
        std::set<ActorId> sellers;
        for (const auto* observed : quotes) {
            const auto& quote = observed->quote;
            if (!sellers.insert(quote.seller).second) continue; // a seller's stock belongs to a single ledger
            const auto price = quote.unit_price.value();
            physical_ += std::min(observed->available.value(), physical_limit - physical_);
            const auto quantity = std::min({observed->available.value(), units - saleable, (cash - spent) / price});
            if (quantity > 0) {
                saleable += quantity;
                spent += quantity * price;
                lots_.push_back({quote.id, quote.unit_price, saleable, spent});
            }
        }
    }

    Count physical() const { return physical_; }
    Count affordable(Count cash) const {
        const auto next = std::upper_bound(lots_.begin(), lots_.end(), cash,
            [](Count budget, const Lot& lot) { return budget < lot.cost_through; });
        const auto prior = next == lots_.begin() ? lots_.end() : std::prev(next);
        const Count units = prior == lots_.end() ? 0 : prior->through;
        const Count cost = prior == lots_.end() ? 0 : prior->cost_through;
        if (next == lots_.end()) return units;
        return units + (cash - cost) / next->price.value();
    }
    Count cost(Count units) const {
        if (!units) return 0;
        const auto lot = std::lower_bound(lots_.begin(), lots_.end(), units,
            [](const Lot& row, Count requested) { return row.through < requested; });
        return lot->cost_through - (lot->through - units) * lot->price.value();
    }
    void appendOrders(Count units, std::vector<FoodOrderChoice>& orders) const {
        Count prior = 0;
        for (const auto& lot : lots_) {
            if (units <= prior) break;
            const auto take = std::min(units, lot.through) - prior;
            orders.push_back({lot.id, product_, Quantity(take), lot.price.multiply(take)});
            prior = lot.through;
        }
    }

private:
    ProductId product_;
    Count physical_ = 0;
    std::vector<Lot> lots_;
};

struct Mix { Count bread = 0; Count wheat = 0; Count coverage = 0; Count cost = 0; };

Quantity heldFood(const Observation& observation, const FoodChoiceSettings& settings) {
    auto remaining = observation.objective.required;
    for (const auto& item : observation.self.inventory) {
        if (item.product == settings.wheat || item.product == settings.bread) {
            const auto unit_value = item.product == settings.wheat ? settings.wheat_value : settings.bread_value;
            remaining = remaining.subtract(cappedFoodCredit(item.quantity, unit_value, remaining));
        }
    }
    return observation.objective.required.subtract(remaining);
}

const char* passReason(FoodPlanStatus status) {
    switch (status) {
        case FoodPlanStatus::Satisfied: return "food-complete";
        case FoodPlanStatus::Complete: return "food-no-action";
        case FoodPlanStatus::InsufficientStock: return "out-of-stock";
        case FoodPlanStatus::InsufficientFunds: return "insufficient-funds";
        case FoodPlanStatus::UnitLimit: return "unit-limit";
        case FoodPlanStatus::SearchLimit: return "search-limit";
    }
    throw std::invalid_argument("unknown food plan status");
}

} // namespace

HouseholdFoodPlan planHouseholdFood(const Observation& observation, const FoodChoiceSettings& settings,
                                    const Personality& personality, std::optional<FoodIntentPreference> preference) {
    if (settings.wheat == settings.bread || !settings.wheat_value.value() || !settings.bread_value.value() ||
        settings.plan_search_limit == 0 || observation.objective.product ||
        observation.objective.remaining.value() > observation.objective.required.value()) {
        throw std::invalid_argument("invalid household food objective or settings");
    }
    const auto& objective = observation.objective;
    if (objective.intent.has_value() != preference.has_value() ||
        (preference && (objective.intent != preference->intent ||
                        preference->total_spend_ceiling.value() > objective.budget.value()))) {
        throw std::invalid_argument("food preference ceiling must belong to the current intent");
    }
    const auto prior_ceiling = preference ? preference->total_spend_ceiling : Money(0);
    const auto held = objective.intent ? objective.secured : heldFood(observation, settings);
    const auto remaining = objective.intent ? objective.remaining : objective.required.subtract(held);
    HouseholdFoodPlan result{FoodPlanStatus::Satisfied, held, remaining, Quantity(0), Money(0), prior_ceiling, Money(0), {}};
    if (!remaining.value()) return result;

    const auto allowed_cash = std::min({observation.self.cash.value(), observation.constraints.max_amount.value(),
        objective.intent ? objective.budget.subtract(objective.spent).value() : objective.budget.value()});
    const auto units = objective.intent ? objective.remaining_units.value() :
        observation.constraints.max_quantity.value();
    if (units == 0) {
        result.status = FoodPlanStatus::UnitLimit;
        return result;
    }
    const auto bread_limit = foodQuantityCeiling(remaining, settings.bread_value);
    const auto wheat_limit = foodQuantityCeiling(remaining, settings.wheat_value);
    const PriceCurve bread(observation, settings.bread, std::min(units, bread_limit), bread_limit, allowed_cash);
    const PriceCurve wheat(observation, settings.wheat, std::min(units, wheat_limit), wheat_limit, allowed_cash);
    const auto max_bread = bread.affordable(allowed_cash);
    if (static_cast<std::uint64_t>(max_bread) >= settings.plan_search_limit) {
        result.status = FoodPlanStatus::SearchLimit;
        return result;
    }

    const auto enumerate = [&](Count budget, const auto& accept) {
        const auto limit = std::min(max_bread, bread.affordable(budget));
        for (Count b = 0; b <= limit; ++b) {
            const auto bread_credit = cappedFoodCredit(Quantity(b), settings.bread_value, remaining);
            const auto missing = remaining.subtract(bread_credit);
            const auto available_cash = budget - bread.cost(b);
            const auto w = std::min({wheat.affordable(available_cash), units - b,
                                     foodQuantityCeiling(missing, settings.wheat_value)});
            const auto coverage = bread_credit.add(cappedFoodCredit(Quantity(w), settings.wheat_value, missing));
            accept(Mix{b, w, coverage.value(), bread.cost(b) + wheat.cost(w)});
            if (b == limit) break;
        }
    };
    Mix cheapest;
    enumerate(allowed_cash, [&](const Mix& mix) {
        if (mix.coverage > cheapest.coverage || (mix.coverage == cheapest.coverage && mix.cost < cheapest.cost)) {
            cheapest = mix;
        }
    });
    const auto reserve = checkedScaleDown(settings.maximum_reserve.value(), personality.get(Trait::CashCaution), 10000);
    const auto desired_cash = std::max<Count>(0, observation.self.cash.value() - reserve);
    const auto budget = objective.intent || cheapest.coverage < remaining.value() ? allowed_cash :
        std::max(cheapest.cost, std::min(allowed_cash, desired_cash));
    const auto extra_budget = checkedScaleDown(budget - cheapest.cost, personality.get(Trait::BreadPreference), 10000);
    const auto preferred_limit = preference
        ? std::max(cheapest.cost, std::min(budget, std::max<Count>(0, prior_ceiling.value() - objective.spent.value())))
        : cheapest.cost + extra_budget;
    Mix preferred = cheapest;
    enumerate(preferred_limit, [&](const Mix& mix) {
        if (mix.coverage == cheapest.coverage && (mix.bread > preferred.bread ||
            (mix.bread == preferred.bread && mix.cost < preferred.cost))) preferred = mix;
    });
    result.budget = Money(budget);
    result.preference_spend_ceiling = preference ? prior_ceiling : Money(preferred_limit);
    result.cost = Money(preferred.cost);
    result.purchase_credit = Quantity(preferred.coverage);
    if (preferred.coverage == remaining.value()) {
        result.status = FoodPlanStatus::Complete;
    } else {
        const bool bread_first = settings.bread_value.value() >= settings.wheat_value.value();
        const auto first_stock = bread_first ? bread.physical() : wheat.physical();
        const auto second_stock = bread_first ? wheat.physical() : bread.physical();
        const auto first_value = bread_first ? settings.bread_value : settings.wheat_value;
        const auto second_value = bread_first ? settings.wheat_value : settings.bread_value;
        const auto physicalCredit = [&](Count unit_limit) {
            const auto first = std::min(unit_limit, first_stock);
            const auto second = std::min(unit_limit - first, second_stock);
            const auto credit = cappedFoodCredit(Quantity(first), first_value, remaining);
            return credit.add(cappedFoodCredit(Quantity(second), second_value, remaining.subtract(credit)));
        };
        if (physicalCredit(units).value() > preferred.coverage) {
            result.status = FoodPlanStatus::InsufficientFunds;
        } else if (physicalCredit(remaining.value()).value() > preferred.coverage) {
            result.status = FoodPlanStatus::UnitLimit;
        } else {
            result.status = FoodPlanStatus::InsufficientStock;
        }
    }
    bread.appendOrders(preferred.bread, result.orders);
    wheat.appendOrders(preferred.wheat, result.orders);
    return result;
}

std::vector<Candidate> householdFoodCandidates(const Observation& observation, const HouseholdFoodPlan& plan) {
    std::vector<Candidate> result{{"pass", PassAction{passReason(plan.status)}}};
    if (plan.remaining_need.value() && plan.status != FoodPlanStatus::SearchLimit) {
        const auto& objective = observation.objective;
        if (!objective.intent) {
            result.push_back({"food-budget", SetPurchaseIntentAction{objective.purpose, {}, {},
                objective.required, plan.budget}});
        } else if (!plan.orders.empty()) {
            const auto& next = plan.orders.front();
            const auto order_size = std::min(next.quantity.value(), observation.constraints.max_quantity.value());
            if (order_size > 0) {
                const auto per_unit = Money(next.cost.value() / next.quantity.value());
                result.push_back({"food-order", PlaceOrderAction{*objective.intent, next.quote,
                    Quantity(order_size), per_unit.multiply(order_size), false}});
            }
        }
    }
    return result;
}

HouseholdFoodRequest makeHouseholdFoodRequest(const ActorRegistry& registry, const SettlementService& ledger,
    DecisionDraft draft, const FoodChoiceSettings& settings, std::optional<FoodIntentPreference> preference) {
    const auto& person = registry.actor(draft.actor);
    if (person.kind != ActorKind::Person || !person.personality || draft.time.phase != 8 ||
        !(ledger.foodUnitValue(settings.wheat) == settings.wheat_value) ||
        !(ledger.foodUnitValue(settings.bread) == settings.bread_value)) {
        throw std::invalid_argument("food request must match the household and ledger conversions");
    }
    const auto current = ledger.foodIntent(draft.actor, draft.time.day);
    if (current) {
        if (!preference || preference->intent != current->id ||
            (draft.parameters.existing_intent && draft.parameters.existing_intent != current->id)) {
            throw std::invalid_argument("the current food intent needs its frozen preference ceiling");
        }
        draft.parameters.existing_intent = current->id;
    }
    const auto observed = buildObservation(registry, ledger, draft.actor, draft.time, draft.parameters);
    const auto plan = planHouseholdFood(observed, settings, *person.personality, preference);
    draft.candidates = householdFoodCandidates(observed, plan);
    return {makeDecisionRequest(registry, ledger, std::move(draft)), plan.preference_spend_ceiling};
}

DecisionResponse HouseholdFoodPolicy::decide(const DecisionRequest& request) const {
    if (!request.details() || request.time().phase != 8 || request.actorId() != request.controllerPersonId()) {
        throw std::invalid_argument("household food policy requires a phase 8 household request");
    }
    const auto& chosen = request.candidates().back();
    const auto* intent = std::get_if<SetPurchaseIntentAction>(&chosen.action);
    const bool food_choice = (chosen.id == "food-budget" && intent && !intent->existing && !intent->product) ||
        (chosen.id == "food-order" && std::holds_alternative<PlaceOrderAction>(chosen.action) &&
         !request.details()->observation.objective.product);
    if (!food_choice && !std::holds_alternative<PassAction>(chosen.action)) {
        throw std::invalid_argument("candidate does not belong to the household food policy");
    }
    return {"decision.v1", request.decisionId(), request.inputHash(), chosen.id,
            food_choice ? ReasonCode::FoodPriority : ReasonCode::NoAction};
}

} // namespace economy
