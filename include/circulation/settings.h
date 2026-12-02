#pragma once

#include "core/actor_registry.h"

#include <set>

namespace economy::circulation {

inline constexpr unsigned schema_v1 = 1;
inline constexpr char coefficients_v1[] = "proposal-20261111-v1";

struct Products {
    ProductId wheat;
    ProductId wood;
    ProductId bread;
    ProductId tools;

    std::set<ProductId> ids() const { return {wheat, wood, bread, tools}; }
};

struct Life {
    std::int64_t need;
    std::int64_t labor_base;
    std::int64_t labor_min;
};

struct DayZero {
    std::int64_t fulfilled;
    std::int64_t shortage_days;
    std::int64_t fasting_days;
};

struct Recipe {
    std::map<ProductId, std::int64_t> inputs;
    ProductId output;
    std::int64_t units_per_batch;
    std::int64_t labor_without_tool;
    std::int64_t labor_with_tool;
};

enum class ProcurementRoute { Producer, Merchant };

struct Producer {
    std::string recipe;
    std::int64_t max_daily_batches;
    std::int64_t wage_per_slot;
    std::int64_t max_slots;
    std::int64_t target_stock_days;
    std::map<ProductId, std::set<ProcurementRoute>> procurement;
};

struct Merchant {
    std::int64_t units_per_labor;
    std::int64_t wage_per_slot;
    std::int64_t max_slots;
};

struct Tools {
    std::int64_t durability;
    std::int64_t wear_per_batch;
    std::int64_t initial_usable_day;
    std::int64_t acquisition_delay;
};

struct Settings {
    Products products;
    Tools tools;
    unsigned schema = schema_v1;
    std::string coefficient_version = coefficients_v1;
    std::uint64_t seed = 0;
    std::map<ProductId, std::int64_t> food_units;
    std::map<ActorId, Life> life;
    std::map<ActorId, DayZero> day_zero;
    std::map<std::string, Recipe> recipes;
    std::map<ActorId, Producer> producers;
    std::map<ActorId, Merchant> merchants;
};

class ValidatedSettings {
public:
    const Settings& values() const noexcept { return values_; }
    Quantity firstCapacity(ActorId person) const { return capacities_.at(person); }
    Quantity totalNeed() const noexcept { return need_; }

private:
    friend ValidatedSettings validateSettings(const ActorRegistry&, const Settings&);
    ValidatedSettings(Settings values, std::map<ActorId, Quantity> capacities, Quantity need)
        : values_(std::move(values)), capacities_(std::move(capacities)), need_(need) {}

    Settings values_;
    std::map<ActorId, Quantity> capacities_;
    Quantity need_;
};

// The first day and every subsequent day apply the same bounded integer rule.
inline Quantity laborFromFulfillment(const Life& life, Quantity fulfilled) {
    if (life.need <= 0 || life.labor_min <= 0 || life.labor_base < life.labor_min ||
        fulfilled.value() > life.need) {
        throw std::invalid_argument("invalid labor inputs");
    }
    return Quantity(checkedAdd(life.labor_min, checkedScaleDown(
        life.labor_base - life.labor_min, fulfilled.value(), life.need)));
}

namespace detail {

inline void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

inline bool hasKind(const ActorRegistry& registry, ActorId id, ActorKind kind) {
    try {
        const auto& actor = registry.actor(id);
        return actor.active && actor.kind == kind;
    } catch (const std::out_of_range&) {
        return false;
    }
}

inline bool hasRegisteredStore(const ActorRegistry& registry, ActorId id) {
    try {
        registry.storeFor(id);
        return true;
    } catch (const std::out_of_range&) {
        return false;
    }
}

inline std::int64_t sumQuantities(const std::map<ProductId, std::int64_t>& quantities) {
    std::int64_t total = 0;
    for (const auto& entry : quantities) total = checkedAdd(total, entry.second);
    return total;
}

} // namespace detail

inline ValidatedSettings validateSettings(const ActorRegistry& registry, const Settings& s) {
    using detail::require;
    const auto known = s.products.ids();
    require(s.schema == schema_v1 && s.coefficient_version == coefficients_v1,
            "unsupported circulation settings version");
    require(known.size() == 4, "product roles must be distinct");
    require(s.food_units.size() == 2 && s.food_units.count(s.products.wheat) &&
            s.food_units.count(s.products.bread), "only wheat and bread are food");
    for (const auto& food : s.food_units) require(food.second > 0, "invalid food conversion");
    const auto& tools = s.tools;
    require(tools.durability > 0 && tools.wear_per_batch > 0 &&
            tools.wear_per_batch <= tools.durability && tools.initial_usable_day == 1 &&
            tools.acquisition_delay > 0, "invalid tool settings");
    checkedAdd(tools.initial_usable_day, tools.acquisition_delay);

    require(s.life.size() == registry.population() && s.life.size() == s.day_zero.size(),
            "each person requires life settings and explicit Day 0 data");
    Quantity total_need(0), total_base(0), total_minimum(0);
    std::map<ActorId, Quantity> capacities;
    for (const auto& [id, life] : s.life) {
        require(detail::hasKind(registry, id, ActorKind::Person) && s.day_zero.count(id),
                "life settings refer to unknown or inactive person");
        const auto& zero = s.day_zero.at(id);
        const auto capacity = laborFromFulfillment(life, Quantity(zero.fulfilled));
        require(zero.shortage_days >= 0 && zero.fasting_days >= 0 &&
                zero.fasting_days <= zero.shortage_days &&
                ((zero.fulfilled == life.need) == (zero.shortage_days == 0)) &&
                ((zero.fulfilled == 0) == (zero.fasting_days > 0)),
                "Day 0 fulfillment disagrees with streaks");
        total_need = total_need.add(Quantity(life.need));
        total_base = total_base.add(Quantity(life.labor_base));
        total_minimum = total_minimum.add(Quantity(life.labor_min));
        for (const auto& food : s.food_units) checkedMultiply(life.need, food.second);
        capacities.emplace(id, capacity);
    }

    for (const auto& [key, recipe] : s.recipes) {
        const bool primary = recipe.output == s.products.wheat || recipe.output == s.products.wood;
        require(!key.empty() && known.count(recipe.output) && primary == recipe.inputs.empty() &&
                recipe.units_per_batch > 0 && recipe.labor_with_tool > 0 &&
                recipe.labor_without_tool >= recipe.labor_with_tool, "invalid recipe");
        for (const auto& [product, units] : recipe.inputs) {
            require(units > 0 && product != recipe.output && product != s.products.tools &&
                    known.count(product), "invalid recipe material");
        }
        detail::sumQuantities(recipe.inputs);
        if (recipe.output == s.products.tools) checkedMultiply(recipe.units_per_batch, tools.durability);
    }

    std::int64_t total_wages = 0;
    std::int64_t total_handling = 0;
    std::int64_t total_work = 0;
    std::int64_t total_materials = 0;
    std::map<ProductId, std::int64_t> total_output;
    for (const auto& [id, producer] : s.producers) {
        require(detail::hasKind(registry, id, ActorKind::Business) && !s.merchants.count(id) &&
                !detail::hasRegisteredStore(registry, id) && s.recipes.count(producer.recipe) &&
                producer.max_daily_batches > 0 &&
                producer.wage_per_slot > 0 && producer.max_slots > 0 &&
                producer.target_stock_days >= 0, "invalid producer profile");
        const auto& recipe = s.recipes.at(producer.recipe);
        const auto batches = producer.max_daily_batches;
        const auto output = checkedMultiply(batches, recipe.units_per_batch);
        auto& aggregate = total_output[recipe.output];
        aggregate = checkedAdd(aggregate, output);
        checkedMultiply(output, producer.target_stock_days);
        total_work = checkedAdd(total_work, checkedMultiply(batches, recipe.labor_without_tool));
        checkedMultiply(batches, tools.wear_per_batch);
        total_materials = checkedAdd(total_materials, checkedMultiply(batches, detail::sumQuantities(recipe.inputs)));
        if (recipe.output == s.products.tools) checkedMultiply(aggregate, tools.durability);
        total_wages = checkedAdd(total_wages, checkedMultiply(producer.max_slots, producer.wage_per_slot));
        for (const auto& [product, units] : recipe.inputs) {
            require(producer.procurement.count(product), "missing material procurement route");
        }
        for (const auto& [product, routes] : producer.procurement) {
            require((recipe.inputs.count(product) || product == s.products.tools) && !routes.empty(),
                    "invalid procurement route");
            for (auto route : routes) require(route == ProcurementRoute::Producer ||
                                              route == ProcurementRoute::Merchant, "unknown procurement route");
        }
    }
    for (const auto& [id, merchant] : s.merchants) {
        require(detail::hasKind(registry, id, ActorKind::Business) &&
                merchant.units_per_labor > 0 && merchant.wage_per_slot > 0 &&
                merchant.max_slots > 0, "invalid merchant profile");
        try {
            require(registry.store(registry.storeFor(id)).active, "inactive merchant store");
        } catch (const std::out_of_range&) {
            throw std::invalid_argument("merchant requires a registered store");
        }
        total_wages = checkedAdd(total_wages, checkedMultiply(merchant.max_slots, merchant.wage_per_slot));
        total_handling = checkedAdd(total_handling, checkedMultiply(merchant.max_slots, merchant.units_per_labor));
    }
    require(s.producers.size() + s.merchants.size() == (registry.actorCount() - registry.population() - 2),
            "each business requires one circulation profile");
    return ValidatedSettings(s, std::move(capacities), total_need);
}

} // namespace economy::circulation
