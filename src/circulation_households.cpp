#include "circulation/households.h"
#include "circulation/production_plan.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace economy::circulation {

std::map<ProductId, Quantity> selectMeal(const std::map<ProductId, Quantity>& inventory, Quantity need,
    const FoodChoiceSettings& settings, const Personality& personality) {
    if (!settings.wheat_value.value() || !settings.bread_value.value() ||
        settings.wheat == settings.bread || !settings.plan_search_limit) {
        throw std::invalid_argument("invalid meal conversion");
    }
    const auto held = [&](ProductId product) {
        const auto found = inventory.find(product);
        return found == inventory.end() ? 0 : found->second.value();
    };
    const auto max_bread = std::min(held(settings.bread), foodQuantityCeiling(need, settings.bread_value));
    if (static_cast<std::uint64_t>(max_bread) >= settings.plan_search_limit) {
        throw std::length_error("meal choices exceed the configured exact search limit");
    }
    std::int64_t best_bread = 0, best_wheat = 0, best_fulfilled = 0, best_excess = 0;
    for (std::int64_t bread = 0;; ++bread) {
        const auto bread_food = settings.bread_value.multiply(bread);
        const auto remaining = Quantity(std::max<std::int64_t>(0, need.value() - bread_food.value()));
        const auto wheat = std::min(held(settings.wheat), foodQuantityCeiling(remaining, settings.wheat_value));
        const auto consumed = bread_food.add(settings.wheat_value.multiply(wheat)).value();
        const auto fulfilled = std::min(need.value(), consumed);
        const auto excess = consumed - fulfilled;
        const bool bread_first = personality.get(Trait::BreadPreference) || settings.bread < settings.wheat;
        const bool preference = bread_first ? bread > best_bread : wheat > best_wheat;
        if (fulfilled > best_fulfilled ||
            (fulfilled == best_fulfilled && (excess < best_excess || (excess == best_excess && preference)))) {
            best_bread = bread;
            best_wheat = wheat;
            best_fulfilled = fulfilled;
            best_excess = excess;
        }
        if (bread == max_bread) break;
    }
    std::map<ProductId, Quantity> result;
    if (best_bread) result.emplace(settings.bread, Quantity(best_bread));
    if (best_wheat) result.emplace(settings.wheat, Quantity(best_wheat));
    return result;
}

} // namespace economy::circulation

namespace {

using namespace economy;
using namespace economy::circulation;

FoodChoiceSettings foodChoice(const HouseholdCycle& cycle) {
    const auto& values = cycle.settings.values();
    return {values.products.wheat, values.products.bread,
        Quantity(values.food_units.at(values.products.wheat)), Quantity(values.food_units.at(values.products.bread)),
        cycle.maximum_cash_reserve, cycle.plan_search_limit};
}

DecisionDraft foodDraft(const HouseholdCycle& cycle, ActorId actor, GameTime time, ObservationParameters parameters) {
    return {cycle.run_id, "d" + std::to_string(time.day) + ".p" + std::to_string(time.phase) +
        ".a" + std::to_string(actor.value()) + ".food.s" + std::to_string(time.sequence_in_day),
        actor, time, "food", {cycle.config_hash, "traits.v1", "food.v1", "rule.v1"}, std::move(parameters), {}};
}

} // namespace

using namespace economy;
using namespace economy::circulation;

void RuntimeGoods::validateHouseholdCycle(const HouseholdCycle& cycle, std::uint64_t day,
    const std::map<ActorId, Quantity>& capacities, const std::set<ActorId>& businesses) const {
    if (cycle.day != day || service_.openDay() != day || !pending_life_.empty() ||
        !validDecisionId(cycle.run_id) || !validHash(cycle.config_hash) ||
        !cycle.plan_search_limit || !cycle.max_orders_per_household || !cycle.purchases.empty() || !cycle.meals.empty() ||
        cycle.people.size() != capacities.size()) {
        throw std::invalid_argument("invalid household circulation day");
    }
    const auto config = foodChoice(cycle);
    if (food_units_.size() != 2 || !(service_.foodUnitValue(config.wheat) == config.wheat_value) ||
        !(service_.foodUnitValue(config.bread) == config.bread_value)) {
        throw std::invalid_argument("household food conversions do not match settlement");
    }
    for (const auto& [actor, capacity] : capacities) {
        const auto& person = cycle.people.at(actor);
        if (person.person() != actor || person.day() != day || !cycle.settings.values().life.count(actor) ||
            static_cast<std::uint64_t>(foodQuantityCeiling(person.needs().food_required, config.bread_value)) >=
                cycle.plan_search_limit) {
            throw std::invalid_argument("household state or meal bounds do not match today's actor");
        }
        if (day == 1) {
            const auto& opening = cycle.settings.values().day_zero.at(actor);
            if (!(capacity == cycle.settings.firstCapacity(actor)) ||
                !person.matchesDay(cycle.settings, capacity, opening.shortage_days, opening.fasting_days)) {
                throw std::invalid_argument("household state does not match validated opening settings");
            }
        } else {
            const auto previous = service_.lastCommittedLife(actor);
            const auto& rules = person.rules();
            if (!previous || !(previous->next_capacity == capacity) || !(previous->need == person.needs().food_required) ||
                previous->labor_base.value() != rules.labor_base || previous->labor_min.value() != rules.labor_min ||
                !person.matchesDay(cycle.settings, capacity, previous->shortage_days, previous->fasting_days)) {
                throw std::invalid_argument("household state does not match the previous committed day");
            }
        }
    }
    std::set<std::pair<ActorId, ProductId>> ids;
    for (const auto& quote : cycle.retail) {
        if (!businesses.count(quote.seller) || !isRetailer(quote.seller) || !service_.isFoodProduct(quote.product) ||
            !quote.price.value() || !validPlanCounter(quote.version) || !ids.emplace(quote.seller, quote.product).second) {
            throw std::invalid_argument("invalid or duplicate household retail quote");
        }
    }
}

void RuntimeGoods::openRetailQuotes(const HouseholdCycle& cycle) {
    if (cycle.day != day_) throw std::invalid_argument("household retail quotes must belong to today's market");
    for (const auto& row : cycle.retail) {
        service_.publishQuote(row.seller, row.product, row.price, day_, row.version,
                              TradeChannel::Retail, registry_.storeFor(row.seller));
    }
}

FoodPurchases RuntimeGoods::buyHouseholdFood(const HouseholdCycle& cycle, ActorId person) {
    const auto current = cycle.people.at(person).needs();
    const auto config = foodChoice(cycle);
    ObservationParameters params;
    params.purpose = "food";
    params.required = current.food_required;
    params.life_capacity = current.labor_capacity;
    params.budget = Money(cash(person));
    params.constraints.max_quantity = current.food_required;
    params.constraints.max_amount = params.budget;
    params.constraints.channels = {TradeChannel::Retail};
    FoodPurchases output;
    std::optional<FoodIntentPreference> preference;
    while (output.orders < cycle.max_orders_per_household) {
        const auto time = GameTime(day_, 8, ++sequence_);
        const auto packet = makeHouseholdFoodRequest(registry_, service_, foodDraft(cycle, person, time, params),
                                                      config, preference);
        const auto selected = DecisionInvocation(packet.decision, cycle.run_id).invokeLocal(HouseholdFoodPolicy(),
            registry_, service_, [&] { return CommandId(++command_); });
        if (selected.receipt.status == ReceiptStatus::Passed) {
            output.search_limit_reached = std::get<PassAction>(selected.selected.action).reason == "search-limit";
            break;
        }
        if (std::holds_alternative<SetPurchaseIntentAction>(selected.selected.action)) {
            if (selected.receipt.status != ReceiptStatus::Applied || !selected.receipt.intent) {
                throw std::logic_error("household food intention was not registered");
            }
            output.intent = selected.receipt.intent;
            params.existing_intent = selected.receipt.intent;
            preference = FoodIntentPreference{*output.intent, packet.preference_spend_ceiling};
            continue;
        }
        const auto& order = std::get<PlaceOrderAction>(selected.selected.action);
        ++output.orders;
        if (!selected.settlement) throw std::logic_error("household food order lacks a settlement");
        if (selected.receipt.status == ReceiptStatus::Rejected) {
            output.rejected_orders.push_back(selected.settlement->reason);
            params.excluded_quotes.insert(order.quote_id);
        } else if (selected.receipt.status != ReceiptStatus::Applied && selected.receipt.status != ReceiptStatus::Partial) {
            throw std::logic_error("household food order did not settle");
        }
        if (selected.settlement->reason == SettlementReason::HandlingLimit) {
            const auto quote = service_.quote(order.quote_id);
            const auto unfilled = order.quantity.subtract(selected.settlement->filled_quantity);
            const auto still_missing = current.food_required.subtract(output.capacity_blocked);
            output.capacity_blocked = output.capacity_blocked.add(cappedFoodCredit(unfilled,
                *service_.foodUnitValue(quote.product), still_missing));
            if (const auto holding = service_.merchantHandling(quote.seller, day_); holding && !holding->remaining.value()) {
                for (const auto& listed : service_.publicQuotes(day_)) {
                    if (listed.seller == quote.seller) params.excluded_quotes.insert(listed.id);
                }
            }
        }
    }
    if (output.intent) {
        const auto finalized = service_.intent(*output.intent);
        output.spending = finalized.spent;
        output.secured = finalized.fulfilled;
        output.search_limit_reached |= finalized.remainingNeed().value() && output.orders == cycle.max_orders_per_household;
    }
    return output;
}

CompletedLifeDay RuntimeGoods::eatHouseholdMeal(const HouseholdCycle& cycle, ActorId person) {
    const auto& life = cycle.people.at(person);
    const auto config = foodChoice(cycle);
    const auto& actor = registry_.actor(person);
    const std::map<ProductId, Quantity> inventory{{config.wheat, service_.goodsBalance(person, config.wheat)},
                                                  {config.bread, service_.goodsBalance(person, config.bread)}};
    const auto portions = selectMeal(inventory, life.needs().food_required, config, *actor.personality);
    auto completed = life.completeDay(portions);
    ObservationParameters params;
    params.purpose = "meal";
    params.required = life.needs().food_required;
    params.life_capacity = life.needs().labor_capacity;
    auto draft = foodDraft(cycle, person, GameTime(day_, 9, ++sequence_), std::move(params));
    draft.candidates = {{"pass", PassAction{"nothing-to-eat"}}};
    if (!portions.empty()) draft.candidates.push_back({"eat", ConsumeAction{portions}});
    const auto request = makeDecisionRequest(registry_, service_, std::move(draft));
    const auto selected = DecisionInvocation(request, cycle.run_id).receive(registry_, service_, cycle.run_id,
        {"decision.v1", request.decisionId(), request.inputHash(), request.candidates().back().id,
         portions.empty() ? ReasonCode::NoAction : ReasonCode::FoodPriority}, [&] { return CommandId(++command_); });
    if (selected.receipt.status != (portions.empty() ? ReceiptStatus::Passed : ReceiptStatus::Applied)) {
        throw std::logic_error("household meal was not fully settled");
    }
    return completed;
}

void RuntimeGoods::recordHouseholdDay(const std::map<ActorId, CompletedLifeDay>& meals) {
    if (!pending_life_.empty()) throw std::logic_error("household life data already staged");
    std::map<ActorId, CommittedLifeData> pending;
    for (const auto& [actor, outcome] : meals) {
        const auto& r = outcome.record;
        if (r.person != actor || r.day != day_) throw std::logic_error("household meal belongs to another day or person");
        const auto& rules = outcome.next.rules();
        pending.emplace(actor, CommittedLifeData{r.capacity_today, r.need, r.consumed_food, r.fulfilled,
            r.shortage, r.shortage_days, r.fasting_days, r.capacity_next_day,
            Quantity(rules.labor_base), Quantity(rules.labor_min)});
    }
    pending_life_.swap(pending);
}
