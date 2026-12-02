#include "circulation/primary_production.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace economy::circulation {

std::map<ActorId, PrimaryProductionRule> primaryProductionRules(const ValidatedSettings& settings) {
    const auto& values = settings.values();
    std::map<ActorId, PrimaryProductionRule> rules;
    for (const auto& [actor, producer] : values.producers) {
        const auto& recipe = values.recipes.at(producer.recipe);
        if (!recipe.inputs.empty()) continue;
        rules.emplace(actor, PrimaryProductionRule{producer.recipe, recipe.output, values.products.tools,
            Quantity(producer.max_daily_batches), Quantity(recipe.units_per_batch), Quantity(recipe.labor_without_tool),
            Quantity(recipe.labor_with_tool), Quantity(values.tools.wear_per_batch),
            static_cast<std::uint64_t>(values.tools.initial_usable_day), static_cast<std::uint64_t>(values.tools.acquisition_delay)});
    }
    return rules;
}

} // namespace economy::circulation

using namespace economy;

void RuntimeGoods::validatePrimaryPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
    const std::string& product) const {
    const auto& rule = service_.primaryProductionRule(plan.business);
    if (plan.day != day || !economy::circulation::validPlanCounter(plan.version) || plan.recipe != rule.recipe ||
        products_.at(product) != rule.product || plan.planned_batches.value() > rule.daily_batches.value()) {
        throw std::invalid_argument("primary production plan does not match business and configured recipe");
    }
}

PrimaryProductionPlan RuntimeGoods::producePlannedPrimary(const economy::circulation::BusinessPlan& plan,
    const std::string& run, const std::string& config_hash) {
    if (plan.day != day_ || !economy::circulation::validPlanCounter(plan.version)) {
        throw std::invalid_argument("primary production plan does not belong to today");
    }
    const auto available = service_.planPrimaryProduction(plan.business, day_, plan.planned_batches);
    if (available.recipe != plan.recipe) throw std::invalid_argument("primary production recipe changed");
    const auto time = GameTime(day_, 4, ++sequence_);
    ObservationParameters params;
    params.purpose = "primary-production";
    params.constraints.max_quantity = plan.planned_batches;
    params.constraints.allowed_recipes.insert(plan.recipe);
    const auto decision = "d" + std::to_string(day_) + ".p4.a" + std::to_string(plan.business.value()) +
        ".primary.r" + std::to_string(plan.version) + ".s" + std::to_string(time.sequence_in_day);
    DecisionDraft draft{run, decision, plan.business, time, "primary",
        {config_hash, "traits.v1", "primary.v1", "primary.v1"}, std::move(params),
        {{"pass", PassAction{"no-primary-output"}}}};
    if (available.batches.value()) {
        std::vector<ToolId> tools;
        for (const auto& [id, wear] : available.tool_wear) tools.push_back(id);
        draft.candidates.push_back({"produce", ProduceAction{plan.recipe, available.batches, available.labor, std::move(tools)}});
    }
    const auto request = makeDecisionRequest(registry_, service_, std::move(draft));
    const auto& choice = request.candidates().back();
    const auto response = DecisionResponse{"decision.v1", request.decisionId(), request.inputHash(),
        choice.id, available.batches.value() ? ReasonCode::ProductionTarget : ReasonCode::NoAction};
    const auto applied = DecisionInvocation(request, run).receive(registry_, service_, run, response,
        [&] { return CommandId(++command_); });
    if (applied.receipt.status != (available.batches.value() ? ReceiptStatus::Applied : ReceiptStatus::Passed)) {
        throw std::logic_error("primary production did not match its prepared result");
    }
    return available;
}
