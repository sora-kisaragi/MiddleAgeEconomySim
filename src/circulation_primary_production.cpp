#include "circulation/primary_production.h"
#include "circulation/processing.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace economy::circulation {

namespace {
std::map<ActorId, DatedProductionRule> productionRules(const ValidatedSettings& settings, bool processing) {
    const auto& values = settings.values();
    std::map<ActorId, PrimaryProductionRule> rules;
    for (const auto& [actor, producer] : values.producers) {
        const auto& recipe = values.recipes.at(producer.recipe);
        if (processing == recipe.inputs.empty()) continue;
        rules.emplace(actor, DatedProductionRule{producer.recipe, recipe.output, values.products.tools,
            Quantity(producer.max_daily_batches), Quantity(recipe.units_per_batch), Quantity(recipe.labor_without_tool),
            Quantity(recipe.labor_with_tool), Quantity(values.tools.wear_per_batch),
            static_cast<std::uint64_t>(values.tools.initial_usable_day), static_cast<std::uint64_t>(values.tools.acquisition_delay)});
    }
    return rules;
}


} // namespace

std::map<ActorId, PrimaryProductionRule> primaryProductionRules(const ValidatedSettings& settings) {
    return productionRules(settings, false);
}

std::map<ActorId, DatedProductionRule> processingProductionRules(const ValidatedSettings& settings) {
    return productionRules(settings, true);
}

} // namespace economy::circulation

using namespace economy;

Quantity RuntimeGoods::validatePrimaryPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
    const std::string& product) const {
    return validateProductionPlan(plan, day, product, service_.primaryProductionRule(plan.business));
}

Quantity RuntimeGoods::validateProcessingPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
    const std::string& product) const {
    return validateProductionPlan(plan, day, product, service_.processingProductionRule(plan.business));
}

Quantity RuntimeGoods::validateProductionPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
    const std::string& product, const DatedProductionRule& rule) const {
    if (plan.day != day || !economy::circulation::validPlanCounter(plan.version) || !validDecisionId(plan.recipe) ||
        plan.recipe != rule.recipe ||
        products_.at(product) != rule.product || plan.planned_batches.value() > rule.daily_batches.value()) {
        throw std::invalid_argument("production plan does not match business and configured recipe");
    }
    return rule.units_per_batch.multiply(plan.planned_batches.value());
}

PrimaryProductionPlan RuntimeGoods::producePlannedPrimary(const economy::circulation::BusinessPlan& plan,
    const std::string& run, const std::string& config_hash) {
    return producePlanned(plan, service_.planPrimaryProduction(plan.business, day_, plan.planned_batches),
                          4, run, config_hash);
}

DatedProductionPlan RuntimeGoods::producePlannedProcessing(const economy::circulation::BusinessPlan& plan,
    const std::string& run, const std::string& config_hash) {
    return producePlanned(plan, service_.planProcessingProduction(plan.business, day_, plan.planned_batches),
                          6, run, config_hash);
}

DatedProductionPlan RuntimeGoods::producePlanned(const economy::circulation::BusinessPlan& plan,
    DatedProductionPlan available, unsigned phase, const std::string& run, const std::string& config_hash) {
    if (plan.day != day_ || !economy::circulation::validPlanCounter(plan.version) || available.recipe != plan.recipe) {
        throw std::invalid_argument("production plan does not belong to this day's recipe");
    }
    const auto time = GameTime(day_, phase, ++sequence_);
    ObservationParameters params;
    params.purpose = phase == 4 ? "primary-production" : "processing";
    params.constraints.max_quantity = plan.planned_batches;
    params.constraints.allowed_recipes.insert(plan.recipe);
    const auto decision = "d" + std::to_string(day_) + ".p" + std::to_string(phase) + ".a" +
        std::to_string(plan.business.value()) + ".production.r" + std::to_string(plan.version) + ".s" + std::to_string(time.sequence_in_day);
    DecisionDraft draft{run, decision, plan.business, time, "production",
        {config_hash, "traits.v1", "production.v1", "production.v1"}, std::move(params),
        {{"pass", PassAction{"no-output"}}}};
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
        throw std::logic_error("production did not match its prepared result");
    }
    return available;
}
