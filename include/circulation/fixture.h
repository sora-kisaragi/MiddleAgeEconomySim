#pragma once

#include "circulation/settings.h"
#include "core/product_catalog.h"
#include "core/settlement_service.h"

#include <locale>
#include <sstream>

namespace economy::circulation {

struct FixtureQuote {
    ActorId seller;
    ProductId product;
    TradeChannel channel;
    Money price;
    std::optional<StoreId> store;
};

enum class Activity { Hire, Produce, Buy, Process, Eat };

struct FixtureStep {
    unsigned phase;
    Activity activity;
    ActorId actor;
    std::int64_t quantity;
    std::optional<ActorId> worker = std::nullopt;
    std::optional<ProductId> product = std::nullopt;
    std::string reference;
};

struct FourPersonFixture {
    ActorRegistry registry;
    ValidatedSettings settings;
    FiscalSetup fiscal;
    std::map<std::string, ProductId> product_labels;
    std::map<AccountId, Money> opening_cash;
    std::map<std::string, FixtureQuote> quotes;
    std::vector<FixtureStep> steps;
    std::map<ActorId, Money> closing_cash;
    std::map<ActorId, std::int64_t> profit;
    Money cash_total;

    GoodsSetup goodsSetup() const {
        const auto& config = settings.values();
        GoodsSetup result;
        result.products = config.products.ids();
        for (const auto& [product, units] : config.food_units) {
            result.food_units.emplace(product, Quantity(units));
        }
        result.tool_products.emplace(config.products.tools, ToolDefinition{Quantity(config.tools.durability)});
        for (const auto& [key, recipe] : config.recipes) {
            if (recipe.inputs.empty()) continue;
            ProcessingRecipe processing;
            for (const auto& [product, units] : recipe.inputs) {
                processing.inputs.emplace(product, Quantity(units));
            }
            processing.outputs.emplace(recipe.output, Quantity(recipe.units_per_batch));
            processing.labor_per_batch = Quantity(recipe.labor_without_tool);
            result.recipes.emplace(key, std::move(processing));
        }
        return result;
    }
};

inline FourPersonFixture fourPersonFixture(std::uint64_t seed = 0, bool reverse_specs = false) {
    std::vector<ActorSpec> specs{
        {"farm", "農場", ActorKind::Business, "p0"},
        {"forest", "林業", ActorKind::Business, "p1"},
        {"bakery", "製パン", ActorKind::Business, "p2"},
        {"merchant", "商人", ActorKind::Business, "p3", true},
        {"government", "政府", ActorKind::Government},
        {"lender", "金貸", ActorKind::Lender},
        {"p0", "住民0", ActorKind::Person},
        {"p1", "住民1", ActorKind::Person},
        {"p2", "住民2", ActorKind::Person},
        {"p3", "住民3", ActorKind::Person}};
    if (reverse_specs) std::reverse(specs.begin(), specs.end());
    auto registry = ActorRegistry::fromSpecs(specs, seed);
    const auto id = [&](const std::string& key) { return registry.actorByKey(key).id; };
    const auto farm = id("farm"), forest = id("forest"), bakery = id("bakery"), merchant = id("merchant");
    const auto p0 = id("p0"), p1 = id("p1"), p2 = id("p2"), p3 = id("p3");
    const auto government = id("government"), lender = id("lender");
    auto labels = bindProductIds({{"wheat", "小麦"}, {"wood", "木材"}, {"bread", "パン"}, {"tools", "道具"}});
    const Products products{labels.at("小麦"), labels.at("木材"), labels.at("パン"), labels.at("道具")};
    Settings config{products, Tools{20, 1, 1, 1}, schema_v1, coefficients_v1, seed,
                    {{products.wheat, 1}, {products.bread, 2}}, {}, {}, {}, {}, {}};
    for (auto person : {p0, p1, p2, p3}) {
        config.life.emplace(person, Life{2, 8, 4});
        config.day_zero.emplace(person, DayZero{2, 0, 0});
    }
    config.recipes = {
        {"grain", {{}, products.wheat, 2, 2, 1}},
        {"wood", {{}, products.wood, 2, 2, 1}},
        {"bread", {{{products.wheat, 2}, {products.wood, 1}}, products.bread, 2, 2, 1}},
        {"tool", {{{products.wood, 2}}, products.tools, 1, 2, 1}}};
    config.producers = {
        {farm, {"grain", 2, 3, 4, 1, {}}},
        {forest, {"wood", 1, 6, 2, 1, {}}},
        {bakery, {"bread", 2, 3, 4, 1,
                  {{products.wheat, {ProcurementRoute::Producer}},
                   {products.wood, {ProcurementRoute::Producer}}}}}};
    config.merchants.emplace(merchant, Merchant{4, 6, 2});

    std::map<AccountId, Money> initial;
    for (auto actor : {farm, forest, bakery, merchant, government, lender, p0, p1, p2, p3}) {
        const auto kind = registry.actor(actor).kind;
        initial.emplace(registry.accountFor(actor).id, Money(kind == ActorKind::Business ? 100 : 0));
    }
    std::map<std::string, FixtureQuote> quotes{
        {"wheat-input", {farm, products.wheat, TradeChannel::ProducerInput, Money(2), {}}},
        {"wood-input", {forest, products.wood, TradeChannel::ProducerInput, Money(1), {}}},
        {"bread-wholesale", {bakery, products.bread, TradeChannel::Wholesale, Money(5), {}}},
        {"bread-retail", {merchant, products.bread, TradeChannel::Retail, Money(8), registry.storeFor(merchant)}}};
    std::vector<FixtureStep> steps{
        {3, Activity::Hire, farm, 4, p0, {}, {}},
        {3, Activity::Hire, forest, 2, p1, {}, {}},
        {3, Activity::Hire, bakery, 4, p2, {}, {}},
        {3, Activity::Hire, merchant, 2, p3, {}, {}},
        {4, Activity::Produce, farm, 2, {}, {}, "grain"},
        {4, Activity::Produce, forest, 1, {}, {}, "wood"},
        {5, Activity::Buy, bakery, 4, {}, {}, "wheat-input"},
        {5, Activity::Buy, bakery, 2, {}, {}, "wood-input"},
        {6, Activity::Process, bakery, 2, {}, {}, "bread"},
        {7, Activity::Buy, merchant, 4, {}, {}, "bread-wholesale"}};
    for (auto person : {p0, p1, p2, p3}) {
        steps.push_back({8, Activity::Buy, person, 1, {}, {}, "bread-retail"});
    }
    for (auto person : {p0, p1, p2, p3}) {
        steps.push_back({9, Activity::Eat, person, 1, {}, products.bread, {}});
    }
    std::map<ActorId, Money> closing{
        {farm, Money(96)}, {forest, Money(90)}, {bakery, Money(98)}, {merchant, Money(100)},
        {government, Money(4)}, {lender, Money(0)}, {p0, Money(3)}, {p1, Money(3)}, {p2, Money(3)}, {p3, Money(3)}};
    auto settings = validateSettings(registry, config);
    return {std::move(registry), std::move(settings), FiscalSetup{1000}, std::move(labels),
            std::move(initial), std::move(quotes), std::move(steps), std::move(closing),
            {{farm, -4}, {forest, -10}, {bakery, -2}, {merchant, 0}}, Money(400)};
}

inline ValidatedSettings lifeBoundaryFixture(const FourPersonFixture& fixture, Quantity fulfilled) {
    auto config = fixture.settings.values();
    const auto first = fixture.registry.actorByKey("p0").id;
    config.day_zero.at(first) = {fulfilled.value(), fulfilled.value() < config.life.at(first).need ? 1 : 0,
                                 fulfilled.value() == 0 ? 1 : 0};
    return validateSettings(fixture.registry, config);
}

struct BreadBoundary {
    std::int64_t planned_batches = 2;
    std::int64_t wheat = 4;
    std::int64_t wood = 1;
    std::int64_t labor = 4;
    std::int64_t feasible_batches = 1;
    std::int64_t bread = 2;
    std::int64_t wheat_remaining = 2;
    std::int64_t wood_remaining = 0;
    std::int64_t labor_remaining = 2;
};

inline std::string fixtureManifest(const FourPersonFixture& fixture) {
    const auto& config = fixture.settings.values();
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "schema " << config.schema << "\ncoefficients " << config.coefficient_version << "\nseed "
        << config.seed << "\ntax " << fixture.fiscal.tax_basis_points << "\ncash " << fixture.cash_total.value() << '\n';
    out << "products wheat=" << config.products.wheat.value() << " wood=" << config.products.wood.value()
        << " bread=" << config.products.bread.value() << " tools=" << config.products.tools.value() << '\n';
    const auto& tool = config.tools;
    out << "tools " << tool.durability << ' ' << tool.wear_per_batch << ' ' << tool.initial_usable_day
        << ' ' << tool.acquisition_delay << '\n';
    for (const auto& [p, units] : config.food_units) out << "food " << p.value() << ' ' << units << '\n';
    for (const auto& [p, life] : config.life) {
        const auto& z = config.day_zero.at(p);
        out << "life " << p.value() << ' ' << life.need << ' ' << life.labor_base << ' ' << life.labor_min
            << ' ' << z.fulfilled << ' ' << z.shortage_days << ' ' << z.fasting_days
            << ' ' << fixture.settings.firstCapacity(p).value() << '\n';
    }
    for (const auto& [key, r] : config.recipes) {
        out << "recipe " << key << ' ' << r.output.value() << ' ' << r.units_per_batch
            << ' ' << r.labor_without_tool << ' ' << r.labor_with_tool;
        for (const auto& [p, units] : r.inputs) out << ' ' << p.value() << ':' << units;
        out << '\n';
    }
    for (const auto& [id, p] : config.producers) {
        out << "producer " << id.value() << ' ' << p.recipe << ' ' << p.max_daily_batches << ' '
            << p.wage_per_slot << ' ' << p.max_slots << ' ' << p.target_stock_days << '\n';
        for (const auto& [product, routes] : p.procurement) {
            out << "route " << id.value() << ' ' << product.value();
            for (auto route : routes) out << ' ' << (route == ProcurementRoute::Producer ? "producer" : "merchant");
            out << '\n';
        }
    }
    for (const auto& [id, m] : config.merchants) {
        out << "merchant " << id.value() << ' ' << m.units_per_labor << ' ' << m.wage_per_slot
            << ' ' << m.max_slots << '\n';
    }
    for (const auto& [id, cash] : fixture.opening_cash) {
        const auto actor = fixture.registry.account(id).owner_actor_id;
        const auto& record = fixture.registry.actor(actor);
        out << "initial " << record.key << ' ' << actor.value() << ' ' << id.value() << ' '
            << (record.owner_person_id ? record.owner_person_id->value() : 0) << ' ' << cash.value() << '\n';
    }
    for (const auto& [key, q] : fixture.quotes) {
        out << "quote " << key << ' ' << q.seller.value() << ' ' << q.product.value() << ' '
            << static_cast<int>(q.channel) << ' ' << q.price.value() << ' ' << (q.store ? q.store->value() : 0) << '\n';
    }
    for (const auto& step : fixture.steps) {
        out << "step " << step.phase << ' ' << static_cast<int>(step.activity) << ' ' << step.actor.value()
            << ' ' << step.quantity << ' ' << (step.worker ? step.worker->value() : 0) << ' '
            << (step.product ? step.product->value() : 0) << ' ' << (step.reference.empty() ? "-" : step.reference) << '\n';
    }
    for (const auto& [a, cash] : fixture.closing_cash) {
        out << "closing " << a.value() << ' ' << cash.value() << '\n';
    }
    for (const auto& [a, profit] : fixture.profit) out << "profit " << a.value() << ' ' << profit << '\n';
    const auto person = fixture.registry.actorByKey("p0").id;
    for (std::int64_t fulfilled : {0, 1, 2}) {
        const auto boundary = lifeBoundaryFixture(fixture, Quantity(fulfilled));
        out << "life-boundary " << fulfilled << ' ' << boundary.firstCapacity(person).value() << '\n';
    }
    const BreadBoundary bread;
    out << "bread-boundary " << bread.planned_batches << ' ' << bread.wheat << ' ' << bread.wood
        << ' ' << bread.labor << ' ' << bread.feasible_batches << ' ' << bread.bread << ' '
        << bread.wheat_remaining << ' ' << bread.wood_remaining << ' ' << bread.labor_remaining << '\n';
    return out.str();
}

} // namespace economy::circulation
