#include "circulation/input_procurement.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace {

using namespace economy;
using namespace economy::circulation;

Money remaining(Money total, Money spent) {
    return Money(std::max<std::int64_t>(0, total.value() - spent.value()));
}

Quantity feasibleWithoutMaterials(const Recipe& recipe, Quantity planned, Quantity labor, Quantity tool_batches) {
    const auto assisted = std::min({planned.value(), tool_batches.value(), labor.value() / recipe.labor_with_tool});
    const auto remaining_labor = labor.value() - checkedMultiply(assisted, recipe.labor_with_tool);
    return Quantity(assisted + std::min(planned.value() - assisted, remaining_labor / recipe.labor_without_tool));
}

bool suppliesProduct(const Settings& config, ActorId seller, ProductId product) {
    if (config.merchants.count(seller)) return config.products.ids().count(product) != 0;
    const auto producer = config.producers.find(seller);
    return producer != config.producers.end() && config.recipes.at(producer->second.recipe).output == product;
}

void validateLocalInputTrial(const ProcurementCycle& cycle, std::uint64_t day, const LocalOrderTrial& trial,
                             bool drives_decisions) {
    if ((trial.reverse_input_buyers || trial.input_limits) && day != 1) {
        throw std::invalid_argument("local input trial requires the opening day");
    }
    if (trial.reverse_input_buyers && !drives_decisions) {
        throw std::invalid_argument("local input order requires the configured decision driver");
    }
    if (!trial.input_limits) return;
    const auto& caps = *trial.input_limits;
    const auto& config = cycle.settings.values();
    const auto supplier = config.producers.find(caps.seller);
    const auto quoted = std::any_of(cycle.quotes.begin(), cycle.quotes.end(), [&](const ProcurementQuote& quote) {
        return quote.seller == caps.seller && quote.product == caps.product;
    });
    if (supplier == config.producers.end() || !config.recipes.at(supplier->second.recipe).inputs.empty() ||
        caps.product == config.products.tools || !suppliesProduct(config, caps.seller, caps.product) ||
        !quoted || caps.maximum_by_buyer.empty()) {
        throw std::invalid_argument("local input trial needs a quoted primary input");
    }
    for (const auto& entry : caps.maximum_by_buyer) {
        const auto buyer = entry.first;
        const auto producer = config.producers.find(buyer);
        if (buyer == caps.seller || producer == config.producers.end() || !cycle.plans.count(buyer) ||
            !config.recipes.at(producer->second.recipe).inputs.count(caps.product)) {
            throw std::invalid_argument("local input trial buyer does not plan this input");
        }
    }
}

} // namespace

using namespace economy;
using namespace economy::circulation;

void RuntimeGoods::openProcurementQuotes(const ProcurementCycle& cycle) {
    if (cycle.day != day_) throw std::invalid_argument("procurement quotes must belong to today's market");
    for (const auto& quote : cycle.quotes) {
        std::optional<StoreId> store;
        try { store = registry_.storeFor(quote.seller); } catch (const std::out_of_range&) {}
        service_.publishQuote(quote.seller, quote.product, quote.price, day_, quote.version, TradeChannel::ProducerInput, store);
    }
}

void RuntimeGoods::validateProcurementCycle(const ProcurementCycle& cycle, std::uint64_t day,
    const std::set<ActorId>& participating_businesses) const {
    if (cycle.day != day || !cycle.results.empty() || !validDecisionId(cycle.run_id) || !validHash(cycle.config_hash) ||
        !cycle.maximum_orders_per_business) throw std::invalid_argument("invalid input procurement cycle");
    const auto& config = cycle.settings.values();
    std::set<std::pair<ActorId, ProductId>> quotes;
    for (const auto& quote : cycle.quotes) {
        if (!participating_businesses.count(quote.seller) || !suppliesProduct(config, quote.seller, quote.product) ||
            !quote.price.value() || !validPlanCounter(quote.version) || !quotes.emplace(quote.seller, quote.product).second) {
            throw std::invalid_argument("invalid or duplicate input seller quote");
        }
    }
    for (const auto& [actor, plan] : cycle.plans) {
        const auto producer = config.producers.find(actor);
        if (!participating_businesses.count(actor) || producer == config.producers.end() ||
            plan.operation.business != actor || plan.operation.day != day || !validPlanCounter(plan.operation.version) ||
            plan.operation.recipe != producer->second.recipe ||
            plan.operation.planned_batches.value() > producer->second.max_daily_batches ||
            (config.recipes.at(plan.operation.recipe).inputs.empty() &&
             (!plan.replacement_tools.value() || !producer->second.procurement.count(config.products.tools)))) {
            throw std::invalid_argument("procurement plan does not match a configured producer");
        }
    }
    validateLocalInputTrial(cycle, day, local_order_trial_, drivesDecisions());
}

ProcurementResult RuntimeGoods::procureInputs(const ProcurementCycle& cycle, const ProcurementPlan& plan) {
    validateLocalInputTrial(cycle, day_, local_order_trial_, drivesDecisions());
    const auto actor = plan.operation.business;
    const auto& config = cycle.settings.values();
    const auto& producer = config.producers.at(actor);
    const auto& recipe = config.recipes.at(plan.operation.recipe);
    const auto tool_product = config.products.tools;
    if (cycle.day != day_ || plan.operation.day != day_ || producer.recipe != plan.operation.recipe ||
        (recipe.inputs.empty() && (!plan.replacement_tools.value() || !producer.procurement.count(tool_product)))) {
        throw std::invalid_argument("input procurement needs today's production plan");
    }
    ProcurementResult result;
    Quantity tool_batches(0);
    for (const auto& tool : service_.productionTools(actor, tool_product, day_, config.tools.initial_usable_day,
                                                     config.tools.acquisition_delay)) {
        const auto needed = plan.operation.planned_batches.subtract(tool_batches).value();
        tool_batches = tool_batches.add(Quantity(std::min(needed, tool.remaining_durability.value() / config.tools.wear_per_batch)));
        if (tool_batches == plan.operation.planned_batches) break;
    }
    result.batches_with_labor = feasibleWithoutMaterials(recipe, plan.operation.planned_batches, service_.availableLabor(actor), tool_batches);

    const auto available = [&](const Quote& quote) {
        auto quantity = service_.saleableQuantity(quote.seller, quote.product);
        const auto& limits = local_order_trial_.input_limits;
        if (!limits || quote.seller != limits->seller || quote.product != limits->product) return quantity;
        const auto cap = limits->maximum_by_buyer.find(actor);
        if (cap == limits->maximum_by_buyer.end()) return quantity;
        auto room = cap->second.value();
        for (const auto& trade : service_.recentTrades(day_)) {
            if (trade.time.day == day_ && trade.time.phase == 5 && trade.buyer == actor &&
                trade.seller == quote.seller && trade.product == quote.product) {
                room -= std::min(room, trade.quantity.value());
            }
        }
        return Quantity(std::min(room, quantity.value()));
    };
    PlanningFacts facts{actor, day_, plan.operation.version, Money(0), Quantity(0), Quantity(0), {}, {}, {}, {}};
    for (const auto& quote : service_.publicQuotes(day_)) {
        if (quote.channel == TradeChannel::ProducerInput) facts.offers.push_back({quote, available(quote)});
    }
    const auto offers = economy::circulation::detail::eligibleOffers(cycle.settings, producer, facts,
        local_order_trial_.reverse_equal_price_inputs);
    for (const auto& [product, amount] : recipe.inputs) {
        facts.owned_material.emplace(product, service_.goodsBalance(actor, product));
        if (const auto existing = service_.productIntent(actor, day_, product)) {
            result.intents.emplace(product, existing->id);
            result.material_spending = result.material_spending.add(existing->spent);
        }
    }

    auto initial_budget = plan.operation.budget.materials;
    if (!result.intents.empty()) {
        const auto oldest = std::min_element(result.intents.begin(), result.intents.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });
        initial_budget = Money(std::min(initial_budget.value(), service_.intent(oldest->second).initial_budget.value()));
    }
    const auto budget = [&] { return Money(std::min(cash(actor),
        remaining(initial_budget, result.material_spending).value())); };
    std::set<QuoteId> exhausted;
    const auto materialOffers = [&] {
        auto fresh = offers;
        fresh.erase(std::remove_if(fresh.begin(), fresh.end(), [&](const MaterialOffer& offer) {
            return exhausted.count(offer.quote.id) != 0;
        }), fresh.end());
        std::map<ProductId, std::pair<Quantity, Money>> limits;
        for (const auto& [product, id] : result.intents) {
            const auto intent = service_.intent(id);
            limits.emplace(product, std::make_pair(Quantity(std::min(intent.remainingNeed().value(),
                                                                      intent.remainingUnits().value())),
                                                  intent.remainingBudget()));
        }
        for (auto& offer : fresh) {
            offer.available = available(offer.quote);
            const auto cap = limits.find(offer.quote.product);
            if (cap == limits.end()) continue;
            const auto price = offer.quote.unit_price.value();
            auto& [remaining_units, remaining_cash] = cap->second;
            offer.available = Quantity(std::min({offer.available.value(), remaining_units.value(),
                                                   remaining_cash.value() / price}));
            remaining_units = remaining_units.subtract(offer.available);
            remaining_cash = remaining_cash.subtract(offer.quote.unit_price.multiply(offer.available.value()));
        }
        return fresh;
    };
    const auto materialPlan = [&](Quantity ceiling) {
        auto available = materialOffers();
        auto owned = facts.owned_material;
        for (auto& [product, quantity] : owned) quantity = service_.goodsBalance(actor, product);
        auto high = ceiling.value();
        for (const auto& [product, intent_id] : result.intents) {
            if (recipe.inputs.count(product)) {
                high = std::min(high, service_.intent(intent_id).target_need.value() / recipe.inputs.at(product));
            }
        }
        std::int64_t low = 0;
        const auto cash = budget();
        while (low < high) {
            const auto trial = low + (high - low) / 2 + 1;
            if (economy::circulation::detail::materialBatches(trial, recipe, owned, available, cash)) low = trial;
            else high = trial - 1;
        }
        return std::make_pair(Quantity(low), *economy::circulation::detail::materialBatches(low, recipe, owned, available, cash));
    };
    auto [batches, materials] = materialPlan(result.batches_with_labor);
    result.planned_batches = batches;
    if (plan.operation.planned_batches.value() && !result.batches_with_labor.value()) {
        result.blocked_operation = OperatingReason::Labor;
    } else if (result.batches_with_labor.value() && !batches.value()) {
        const bool can_source_one = std::all_of(recipe.inputs.begin(), recipe.inputs.end(), [&](const auto& item) {
            const auto& [product, units] = item;
            auto need = std::max<std::int64_t>(0, units - facts.owned_material.at(product).value());
            for (const auto& offer : offers) {
                if (offer.quote.product == product) need -= std::min(need, offer.available.value());
            }
            return need == 0;
        });
        result.blocked_operation = can_source_one ? OperatingReason::Cash : OperatingReason::Materials;
    }

    std::set<CommandId> earlier_orders;
    for (const auto& row : service_.orderHistory()) {
        const auto& event = row.event;
        if (event.time.day == day_ && event.time.phase == 5 &&
            (event.state == PurchaseOrderState::Filled || event.state == PurchaseOrderState::PartiallyFilled ||
             event.state == PurchaseOrderState::Rejected) && service_.intent(event.intent_id).actor == actor) {
            earlier_orders.insert(event.command_id);
        }
    }
    const auto prior_orders = earlier_orders.size();
    const auto canOrder = [&] {
        return prior_orders < cycle.maximum_orders_per_business &&
            result.orders < cycle.maximum_orders_per_business - prior_orders;
    };
    const auto select = [&](ObservationParameters params, Candidate choice, bool order) {
        const auto time = GameTime(day_, 5, ++sequence_);
        const auto id = "d" + std::to_string(day_) + ".p5.a" + std::to_string(actor.value()) +
            ".procure.s" + std::to_string(time.sequence_in_day);
        const auto request = makeDecisionRequest(registry_, service_,
            {cycle.run_id, id, actor, time, "input", {cycle.config_hash, "traits.v1", "inputs.v1", "inputs.v1"}, std::move(params),
             {{"pass", PassAction{"no-input-order"}}, std::move(choice)}});
        const auto response = DecisionResponse{"decision.v1", request.decisionId(), request.inputHash(),
            request.candidates().back().id, ReasonCode::Restock};
        if (order) ++result.orders;
        return choose(request, response);
    };
    const auto base = [&](ProductId product, Quantity quantity, Money cap) {
        ObservationParameters params;
        params.purpose = product == tool_product ? "tool-renewal" : "processing-input";
        params.target_product = product;
        params.required = quantity;
        params.budget = cap;
        params.constraints.max_quantity = quantity;
        params.constraints.max_amount = cap;
        params.constraints.channels = {TradeChannel::ProducerInput};
        return params;
    };
    const auto ensureIntent = [&](ProductId product, Quantity required, Money cap) {
        if (auto intent = service_.productIntent(actor, day_, product)) return intent->id;
        const auto params = base(product, required, cap);
        const auto selected = select(params, {"set-intent", SetPurchaseIntentAction{
            params.purpose, {}, product, required, cap}}, false);
        if (selected.receipt.status != ReceiptStatus::Applied || !selected.receipt.intent) {
            throw std::logic_error("processing input intent failed");
        }
        return *selected.receipt.intent;
    };
    const auto place = [&](const MaterialOrder& order, IntentId intent) {
        auto params = base(order.product, order.quantity, order.payment);
        params.existing_intent = intent;
        return select(std::move(params), {"buy-input", PlaceOrderAction{
            intent, order.quote, order.quantity, order.payment, false}}, true);
    };

    for (const auto& [product, required] : materials.required) {
        if (service_.goodsBalance(actor, product).value() < required.value()) {
            result.intents.emplace(product, ensureIntent(product, required, budget()));
        }
    }
    while (!materials.orders.empty() && canOrder()) {
        const auto order = materials.orders.front();
        const auto settled = place(order, result.intents.at(order.product));
        if (settled.receipt.status == ReceiptStatus::Applied) {
            result.material_spending = result.material_spending.add(settled.settlement->amount);
        } else if (settled.receipt.status != ReceiptStatus::Rejected) {
            throw std::logic_error("processing order wasn't applied or rejected");
        }
        if (settled.receipt.status == ReceiptStatus::Rejected) exhausted.insert(order.quote);
        std::tie(batches, materials) = materialPlan(result.planned_batches);
    }
    result.search_limit_reached = !materials.orders.empty() && !canOrder();
    result.batches_with_materials = result.batches_with_labor;
    for (const auto& [product, per_batch] : recipe.inputs) {
        result.batches_with_materials = Quantity(std::min(result.batches_with_materials.value(),
            service_.goodsBalance(actor, product).value() / per_batch));
    }

    auto intent = service_.productIntent(actor, day_, tool_product);
    if (plan.replacement_tools.value() || intent) {
        Money spent = intent ? intent->spent : Money(0);
        const auto toolsWanted = [&] {
            if (!intent) return plan.replacement_tools;
            const auto pending = std::max<std::int64_t>(0, plan.replacement_tools.value() - intent->fulfilled.value());
            return Quantity(std::min({pending, intent->remainingNeed().value(), intent->remainingUnits().value()}));
        };
        auto wanted = toolsWanted();
        if (intent) result.intents.emplace(tool_product, intent->id);
        for (const auto& offer : offers) {
            if (!wanted.value() || !canOrder() || result.search_limit_reached) break;
            if (offer.quote.product != tool_product) continue;
            const auto tool_budget = Money(std::min(cash(actor), remaining(plan.operation.budget.tools, spent).value()));
            const auto available = service_.saleableQuantity(offer.quote.seller, tool_product).value();
            const auto price = offer.quote.unit_price.value();
            const auto qty = std::min({wanted.value(), available, tool_budget.value() / price});
            if (!qty) continue;
            if (!intent) {
                const auto target = service_.goodsBalance(actor, tool_product).add(plan.replacement_tools);
                const auto id = ensureIntent(tool_product, target, tool_budget);
                result.intents.emplace(tool_product, id);
                intent = service_.intent(id);
            }
            const auto quantity = Quantity(std::min(qty, intent->remainingBudget().value() / price));
            if (!quantity.value()) continue;
            const auto order = MaterialOrder{offer.quote.id, tool_product, quantity, offer.quote.unit_price.multiply(quantity.value())};
            const auto settled = place(order, intent->id);
            if (settled.receipt.status == ReceiptStatus::Applied) {
                intent = service_.intent(intent->id);
                spent = intent->spent;
                wanted = toolsWanted();
            }
        }
        result.tool_spending = spent;
        result.search_limit_reached |= wanted.value() && !canOrder();
    }
    if (recipe.inputs.empty()) result.blocked_operation.reset();
    return result;
}
