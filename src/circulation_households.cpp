#include "circulation/households.h"
#include "circulation/production_plan.h"
#include "core/runtime_goods.h"
#include "decision/decision_driver.h"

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

HouseholdFoodPlan foodPotential(Observation observation, const FoodChoiceSettings& config, Money cash,
                                Quantity required, bool unlimited_stock,
                                std::optional<Quantity> remaining_units = std::nullopt) {
    observation.objective = ObservedObjective{"potential", {}, {}, required, Quantity(0), required,
        Quantity(0), Quantity(0), 0, cash, Money(0)};
    observation.self.cash = cash;
    if (remaining_units) observation.self.inventory.clear();
    observation.constraints.max_quantity = remaining_units.value_or(required);
    observation.constraints.max_amount = cash;
    if (unlimited_stock) {
        for (auto& quote : observation.quotes) quote.available = required;
    }
    return planHouseholdFood(observation, config, Personality({0, 0, 0, 0, 0, 0, 0}));
}

// For a fixed number of bread units, buy the cheapest bread first. The
// cheapest additional wheat is either a direct purchase or a purchase in a
// full store whose already reserved bread is moved to another store.
Quantity accessibleFood(const Observation& observation, const FoodChoiceSettings& config, Money budget,
                        Quantity required, std::optional<Quantity> remaining_units,
                        const std::map<ActorId, Quantity>& limits) {
    const auto uncapped = foodPotential(observation, config, budget, required, false, remaining_units);
    if (limits.empty() || !uncapped.purchase_credit.value()) return uncapped.purchase_credit;
    const auto need = uncapped.remaining_need;
    const auto units = remaining_units.value_or(required).value();
    struct Shop {
        std::int64_t room;
        std::int64_t wheat = 0;
        std::int64_t wheat_price = 0;
        std::int64_t bread = 0;
        std::int64_t bread_price = 0;
        std::int64_t reserved_bread = 0;
    };
    std::map<ActorId, Shop> shops_by_id;
    for (const auto& row : observation.quotes) {
        const auto& quote = row.quote;
        if (quote.channel != TradeChannel::Retail || !row.available.value() || quote.unit_price.value() > budget.value() ||
            (quote.product != config.wheat && quote.product != config.bread)) continue;
        const auto cap = limits.find(quote.seller);
        const auto capacity = cap == limits.end() ? units : std::min(units, cap->second.value());
        auto& shop = shops_by_id.try_emplace(quote.seller, Shop{capacity}).first->second;
        if (quote.product == config.wheat) {
            shop.wheat = std::min(row.available.value(), units);
            shop.wheat_price = quote.unit_price.value();
        } else {
            shop.bread = std::min(row.available.value(), units);
            shop.bread_price = quote.unit_price.value();
        }
    }
    std::vector<Shop> opening;
    for (const auto& [actor, shop] : shops_by_id) opening.push_back(shop);
    std::stable_sort(opening.begin(), opening.end(), [](const Shop& lhs, const Shop& rhs) {
        return lhs.bread_price < rhs.bread_price;
    });

    Quantity best(0);
    const auto max_bread = std::min(units, foodQuantityCeiling(need, config.bread_value));
    for (std::int64_t breads = 0;; ++breads) {
        auto shops = opening;
        auto left = budget.value();
        auto bread_needed = breads;
        for (auto& shop : shops) {
            if (!bread_needed || !shop.bread) continue;
            const auto take = std::min({bread_needed, shop.room, shop.bread, left / shop.bread_price});
            shop.bread -= take;
            shop.room -= take;
            shop.reserved_bread = take;
            left -= take * shop.bread_price;
            bread_needed -= take;
        }
        // Extra bread can only make the cheapest bread allocation cost more.
        if (bread_needed) break;
        const auto bread_credit = cappedFoodCredit(Quantity(breads), config.bread_value, need);
        const auto gap = need.subtract(bread_credit);
        const auto wheat_target = std::min(units - breads, foodQuantityCeiling(gap, config.wheat_value));
        std::int64_t wheat = 0;
        while (wheat < wheat_target) {
            struct Purchase {
                std::size_t store;
                std::int64_t price;
                std::int64_t units;
                std::optional<std::size_t> bread_replacement;
            };
            std::optional<Purchase> best_purchase;
            const auto offer = [&](std::size_t store, std::int64_t price, std::int64_t count,
                                   std::optional<std::size_t> replacement) {
                if (count > 0 && price > 0 && price <= left && (!best_purchase || price < best_purchase->price)) {
                    best_purchase.emplace(Purchase{store, price, count, replacement});
                }
            };
            const auto alternate = std::find_if(shops.begin(), shops.end(),
                [](const Shop& shop) { return shop.room > 0 && shop.bread > 0; });
            for (std::size_t i = 0; i < shops.size(); ++i) {
                const auto& shop = shops[i];
                if (!shop.wheat) continue;
                offer(i, shop.wheat_price, std::min(shop.room, shop.wheat), {});
                if (!shop.reserved_bread || alternate == shops.end() || &*alternate == &shop) continue;
                const auto price_change = alternate->bread_price - shop.bread_price;
                if (price_change > left - shop.wheat_price) continue;
                offer(i, shop.wheat_price + price_change,
                    std::min({shop.wheat, shop.reserved_bread, alternate->bread, alternate->room}),
                    static_cast<std::size_t>(alternate - shops.begin()));
            }
            if (!best_purchase) break;
            const auto buy = *best_purchase;
            const auto take = std::min({wheat_target - wheat, buy.units, left / buy.price});
            auto& shop = shops[buy.store];
            shop.wheat -= take;
            if (buy.bread_replacement) {
                auto& replacement = shops[*buy.bread_replacement];
                replacement.room -= take;
                replacement.bread -= take;
                replacement.reserved_bread += take;
                shop.bread += take;
                shop.reserved_bread -= take;
            } else {
                shop.room -= take;
            }
            left -= take * buy.price;
            wheat += take;
        }
        const auto total = bread_credit.add(cappedFoodCredit(Quantity(wheat), config.wheat_value, gap));
        if (total.value() > best.value()) best = total;
        if (best == uncapped.purchase_credit || breads == max_bread) break;
    }
    return best;
}

DecisionDraft foodDraft(const HouseholdCycle& cycle, ActorId actor, GameTime time, ObservationParameters parameters) {
    return {cycle.run_id, "d" + std::to_string(time.day) + ".p" + std::to_string(time.phase) +
        ".a" + std::to_string(actor.value()) + ".food.s" + std::to_string(time.sequence_in_day),
        actor, time, "food", {cycle.config_hash, "traits.v1", "food.v1", "rule.v1"}, std::move(parameters), {}};
}

std::optional<Candidate> unfilledFoodCandidate(Observation observation, const FoodChoiceSettings& config,
    const Personality& personality, const FoodIntentPreference& preference, ActorId person, std::uint64_t day) {
    auto& quotes = observation.quotes;
    quotes.erase(std::remove_if(quotes.begin(), quotes.end(),
        [](const auto& offer) { return offer.available.value() != 0; }), quotes.end());
    for (auto& offer : quotes) offer.available = observation.objective.remaining_units;
    const auto plan = planHouseholdFood(observation, config, personality, preference);
    auto choices = householdFoodCandidates(observation, plan);
    if (choices.size() == 1) return std::nullopt;

    auto& order = std::get<PlaceOrderAction>(choices.back().action);
    const auto selected = std::find_if(quotes.begin(), quotes.end(),
        [&](const auto& row) { return row.quote.id == order.quote_id; });
    if (selected == quotes.end()) throw std::logic_error("unfilled food candidate has no quote");
    std::vector<QuoteId> same_price;
    for (const auto& row : quotes) {
        if (row.quote.channel == selected->quote.channel && row.quote.product == selected->quote.product &&
            row.quote.unit_price == selected->quote.unit_price) same_price.push_back(row.quote.id);
    }
    std::sort(same_price.begin(), same_price.end());
    // Equal quotes should not give the first store everyone's unmet demand.
    const auto count = same_price.size();
    const auto position = ((person.value() - 1) % count + (day - 1) % count) % count;
    order.quote_id = same_price[position];
    return std::move(choices.back());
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
    const auto scheduled_need = service_.scheduledFoodNeed(day);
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
                !person.matchesDay(cycle.settings, capacity, opening.shortage_days, opening.fasting_days, scheduled_need)) {
                throw std::invalid_argument("household state does not match validated opening settings");
            }
        } else {
            const auto previous = service_.lastCommittedLife(actor);
            const auto& rules = person.rules();
            if (!previous || !(previous->next_capacity == capacity) ||
                (!scheduled_need && !(previous->need == person.needs().food_required)) ||
                previous->labor_base.value() != rules.labor_base || previous->labor_min.value() != rules.labor_min ||
                !person.matchesDay(cycle.settings, capacity, previous->shortage_days, previous->fasting_days, scheduled_need)) {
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

FoodPurchases RuntimeGoods::buyHouseholdFood(const HouseholdCycle& cycle, ActorId person,
    const std::optional<std::set<ActorId>>& idle_sellers) {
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
    const auto initial_cash = params.budget;
    std::optional<Observation> opening;
    using Limits = std::map<ActorId, Quantity>;
    const auto handlingLimits = [&](const Observation& observation, Limits& all, Limits& idle) {
        for (const auto& offer : observation.quotes) {
            if (offer.quote.channel != TradeChannel::Retail ||
                (offer.quote.product != config.wheat && offer.quote.product != config.bread)) continue;
            const auto limit = service_.merchantHandling(offer.quote.seller, day_);
            if (!limit) continue;
            all.emplace(offer.quote.seller, limit->remaining);
            if (idle_sellers->count(offer.quote.seller) && !limit->handled.value() && !limit->remaining.value()) {
                idle.emplace(offer.quote.seller, limit->remaining);
            }
        }
    };
    Limits opening_handling, opening_idle;
    if (idle_sellers) {
        opening = buildObservation(registry_, service_, person, GameTime(day_, 8, sequence_ + 1), params);
        handlingLimits(*opening, opening_handling, opening_idle);
        const auto full = foodPotential(*opening, config, initial_cash, current.food_required, true);
        const bool sellers = std::any_of(opening->quotes.begin(), opening->quotes.end(), [&](const auto& offer) {
            return offer.quote.product == config.wheat || offer.quote.product == config.bread;
        });
        output.evidence = FoodShortfallEvidence{full.remaining_need, sellers, full.purchase_credit, Quantity(0),
            Quantity(0), Quantity(0), Quantity(0), Quantity(0), Quantity(0)};
    }
    bool discretionary_pass = false;
    std::optional<FoodIntentPreference> preference;
    const HouseholdFoodPolicy standard;
    const auto& policy = cycle.policy ? *cycle.policy : static_cast<const IDecisionPolicy&>(standard);
    const auto consumeOrder = [&](const DecisionExecution& selected) {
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
            const auto blocked = cappedFoodCredit(unfilled, *service_.foodUnitValue(quote.product), still_missing);
            output.capacity_blocked = output.capacity_blocked.add(blocked);
            const auto holding = service_.merchantHandling(quote.seller, day_);
            if (output.evidence && holding && idle_sellers->count(quote.seller) && !holding->handled.value()) {
                auto& idle = output.evidence->blocked_by_idle_sellers;
                idle = idle.add(blocked);
            }
            if (holding && !holding->remaining.value()) {
                for (const auto& listed : service_.publicQuotes(day_)) {
                    if (listed.seller == quote.seller) params.excluded_quotes.insert(listed.id);
                }
            }
        }
    };
    while (output.orders < cycle.max_orders_per_household) {
        const auto time = GameTime(day_, 8, ++sequence_);
        const auto packet = makeHouseholdFoodRequest(registry_, service_, foodDraft(cycle, person, time, params),
                                                      config, preference);
        const auto selected = choose(packet.decision, policy);
        if (selected.receipt.status == ReceiptStatus::Passed) {
            output.search_limit_reached = packet.decision.candidates().size() == 1 &&
                std::get<PassAction>(selected.selected.action).reason == "search-limit";
            discretionary_pass = packet.decision.candidates().size() > 1;
            break;
        }
        if (std::holds_alternative<SetPurchaseIntentAction>(selected.selected.action)) {
            if (selected.receipt.status != ReceiptStatus::Applied || !selected.receipt.intent) {
                throw std::logic_error("household food intention was not registered");
            }
            output.intent = selected.receipt.intent;
            params.existing_intent = selected.receipt.intent;
            preference = FoodIntentPreference{*output.intent, packet.preference_spend_ceiling};
            if (decision_driver_) {
                const auto& personality = *registry_.actor(person).personality;
                const auto result = decision_driver_->search(person, "food-orders", params, [&](const Observation& observation) {
                    const auto plan = planHouseholdFood(observation, config, personality, preference);
                    auto candidates = householdFoodCandidates(observation, plan);
                    if (candidates.size() != 1 || (plan.status != FoodPlanStatus::InsufficientStock &&
                                                 plan.status != FoodPlanStatus::InsufficientFunds) ||
                        service_.intent(*output.intent).current_plan) return candidates;
                    // Keep one affordable unfilled order through the same ledger as a purchase.
                    // Only consider its hypothetical stock after all real food orders are exhausted.
                    if (auto unmet = unfilledFoodCandidate(observation, config, personality, *preference, person, day_)) {
                        candidates.push_back(std::move(*unmet));
                    }
                    return candidates;
                }, policy, cycle.max_orders_per_household);
                for (const auto& attempted : result.attempts) {
                    if (std::holds_alternative<PlaceOrderAction>(attempted.selected.action)) consumeOrder(attempted);
                }
                if (result.stop == SearchStop::StaleState) throw std::logic_error("household search could not stabilize");
                output.search_limit_reached = result.stop == SearchStop::SearchLimit;
                discretionary_pass = result.stop == SearchStop::PolicyPass;
                break;
            }
            continue;
        }
        consumeOrder(selected);
    }
    std::optional<PurchaseIntent> finalized;
    if (output.intent) {
        finalized = service_.intent(*output.intent);
        output.spending = finalized->spent;
        output.secured = finalized->fulfilled;
        if (!output.evidence) {
            output.search_limit_reached |= finalized->remainingNeed().value() && output.orders == cycle.max_orders_per_household;
        }
    }
    if (output.evidence) {
        auto& evidence = *output.evidence;
        const auto missing = finalized ? finalized->remainingNeed() : evidence.initial_gap;
        const auto policy_budget = finalized ? finalized->initial_budget : initial_cash;
        const auto policy_cover = foodPotential(*opening, config, policy_budget, current.food_required, true).purchase_credit;
        evidence.blocked_by_policy = evidence.affordable_with_all_cash.subtract(policy_cover);
        evidence.blocked_by_handling = output.capacity_blocked.subtract(evidence.blocked_by_idle_sellers);
        const bool stopped_at_cap = missing.value() && output.orders == cycle.max_orders_per_household;
        Quantity live_fillable(0);
        if (missing.value()) {
            const auto live = buildObservation(registry_, service_, person, GameTime(day_, 8, sequence_ + 1), params);
            Limits handling, idle_handling;
            handlingLimits(live, handling, idle_handling);
            const auto remaining_budget = finalized ? finalized->remainingBudget() : initial_cash;
            const Money live_budget(std::min(cash(person), remaining_budget.value()));
            const auto units = finalized ? std::optional<Quantity>(finalized->remainingUnits()) : std::nullopt;
            const auto target = finalized ? missing : current.food_required;
            live_fillable = accessibleFood(live, config, live_budget, target, units, handling);
        }
        if (stopped_at_cap) output.search_limit_reached = live_fillable.value() > 0;
        if (output.search_limit_reached) evidence.blocked_by_search = stopped_at_cap ? live_fillable : missing;
        if (discretionary_pass) evidence.blocked_by_policy = evidence.blocked_by_policy.add(live_fillable);
        const auto real_stock = foodPotential(*opening, config, policy_budget, current.food_required, false).purchase_credit;
        evidence.unavailable_stock = policy_cover.subtract(real_stock);
        const auto after_idle = accessibleFood(*opening, config, policy_budget, current.food_required, {}, opening_idle);
        const auto after_handling = accessibleFood(*opening, config, policy_budget, current.food_required, {}, opening_handling);
        const auto idle = real_stock.subtract(after_idle);
        const auto handling = after_idle.subtract(after_handling);
        if (idle.value() > evidence.blocked_by_idle_sellers.value()) evidence.blocked_by_idle_sellers = idle;
        if (handling.value() > evidence.blocked_by_handling.value()) evidence.blocked_by_handling = handling;
        const auto total_reachable = output.secured.add(Quantity(std::min(live_fillable.value(), missing.value())));
        if (after_handling.value() > total_reachable.value()) {
            evidence.blocked_by_policy = evidence.blocked_by_policy.add(after_handling.subtract(total_reachable));
        }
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
    const auto selected = choose(request, DecisionResponse{"decision.v1", request.decisionId(), request.inputHash(),
        request.candidates().back().id, portions.empty() ? ReasonCode::NoAction : ReasonCode::FoodPriority});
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
