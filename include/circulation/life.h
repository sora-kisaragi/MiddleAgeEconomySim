#pragma once

#include "circulation/settings.h"

namespace economy::circulation {

struct LifeNeeds {
    Quantity food_required;
    Quantity labor_capacity;
};

struct PersonDayState {
    ActorId person;
    std::uint64_t day;
    Quantity capacity_today;
    Quantity need;
    Quantity consumed_food;
    Quantity fulfilled;
    Quantity shortage;
    std::int64_t shortage_days;
    std::int64_t fasting_days;
    Quantity capacity_next_day;
};

struct CompletedLifeDay;

class LifeState {
public:
    static LifeState fromSettings(const ValidatedSettings& settings, ActorId person) {
        const auto& input = settings.values();
        return LifeState(person, input.life.at(person), input.day_zero.at(person),
                         input.products.ids(), input.food_units, settings.firstCapacity(person));
    }

    ActorId person() const noexcept { return person_; }
    std::uint64_t day() const noexcept { return day_; }
    const Life& rules() const noexcept { return life_; }

    // Read-only input for decision observation and the daily labor allocation.
    LifeNeeds needs() const { return {Quantity(life_.need), capacity_}; }

    LifeState withScheduledFoodNeed(Quantity need) const {
        if (!need.value()) throw std::invalid_argument("life need must be positive");
        LifeState result(*this);
        result.life_.need = need.value();
        return result;
    }

    bool matchesDay(const ValidatedSettings& settings, Quantity capacity, std::int64_t shortage_days,
                    std::int64_t fasting_days, std::optional<Quantity> scheduled_need = std::nullopt) const {
        const auto& rules = settings.values();
        const auto& life = rules.life.at(person_);
        return life_.need == (scheduled_need ? scheduled_need->value() : life.need) &&
            life_.labor_base == life.labor_base && life_.labor_min == life.labor_min &&
            known_products_ == rules.products.ids() && food_units_ == rules.food_units && capacity_ == capacity &&
            shortage_days_ == shortage_days && fasting_days_ == fasting_days;
    }

    // Pass actual settled consumption, with one total quantity per product.
    CompletedLifeDay completeDay(const std::map<ProductId, Quantity>& consumed) const;

private:
    LifeState(ActorId person, Life life, DayZero previous, std::set<ProductId> products,
              std::map<ProductId, std::int64_t> food_units, Quantity capacity)
        : person_(person), life_(life), known_products_(std::move(products)),
          food_units_(std::move(food_units)), capacity_(capacity),
          shortage_days_(previous.shortage_days), fasting_days_(previous.fasting_days) {}

    ActorId person_;
    Life life_;
    std::set<ProductId> known_products_;
    std::map<ProductId, std::int64_t> food_units_;
    Quantity capacity_;
    std::int64_t shortage_days_;
    std::int64_t fasting_days_;
    std::uint64_t day_ = 1;
};

struct CompletedLifeDay {
    PersonDayState record;
    LifeState next;
};

inline CompletedLifeDay LifeState::completeDay(const std::map<ProductId, Quantity>& consumed) const {
    if (day_ == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::overflow_error("next life day exceeds game time");
    }
    Quantity food(0);
    for (const auto& [product, units] : consumed) {
        if (!known_products_.count(product)) throw std::invalid_argument("unknown consumed product");
        const auto conversion = food_units_.find(product);
        if (conversion != food_units_.end()) food = food.add(units.multiply(conversion->second));
    }
    const Quantity need(life_.need);
    const Quantity fulfilled(std::min(need.value(), food.value()));
    const Quantity shortage = need.subtract(fulfilled);
    const auto shortage_days = shortage.value() > 0 ? checkedAdd(shortage_days_, 1) : 0;
    const auto fasting_days = fulfilled.value() == 0 ? checkedAdd(fasting_days_, 1) : 0;
    const auto next_capacity = laborFromFulfillment(life_, fulfilled);
    LifeState next(*this);
    ++next.day_;
    next.capacity_ = next_capacity;
    next.shortage_days_ = shortage_days;
    next.fasting_days_ = fasting_days;
    return {PersonDayState{person_, day_, capacity_, need, food, fulfilled, shortage,
                           shortage_days, fasting_days, next_capacity}, std::move(next)};
}

// The fraction is meaningful only if required is nonzero. Each distinct person
// day is weighted by its own required food, even for mixed settings.
struct FoodTotals {
    Quantity fulfilled{0};
    Quantity required{0};
};

inline FoodTotals summarizeFood(const std::vector<PersonDayState>& days,
                                std::optional<ActorId> person = std::nullopt) {
    std::set<std::pair<ActorId, std::uint64_t>> seen;
    FoodTotals total;
    for (const auto& row : days) {
        if (person && row.person != *person) continue;
        if (row.day == 0 || row.day > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
            row.need.value() == 0 ||
            !seen.emplace(row.person, row.day).second) {
            throw std::invalid_argument("invalid or duplicate person-day food record");
        }
        const Quantity capped(std::min(row.need.value(), row.consumed_food.value()));
        if (!(capped == row.fulfilled) || !(row.need.subtract(capped) == row.shortage)) {
            throw std::invalid_argument("inconsistent person-day food record");
        }
        total.fulfilled = total.fulfilled.add(capped);
        total.required = total.required.add(row.need);
    }
    return total;
}

} // namespace economy::circulation
