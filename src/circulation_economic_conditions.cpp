#include "circulation/economic_conditions.h"
#include "circulation/households.h"
#include "circulation/input_procurement.h"
#include "core/runtime_goods.h"

#include <limits>

namespace economy::circulation {
namespace {

constexpr auto last_day = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());

void checkDay(std::uint64_t day, std::uint64_t before) {
    if (!day || day > last_day || before != day - 1) {
        throw std::invalid_argument("economic observations require consecutive days");
    }
}

} // namespace

FoodShortfalls classifyFoodShortfall(const PersonDayState& meal, const FoodShortfallEvidence& e) {
    (void)summarizeFood({meal});
    if (e.initial_gap.value() > meal.need.value() || e.affordable_with_all_cash.value() > e.initial_gap.value()) {
        throw std::invalid_argument("food affordability evidence exceeds the original need");
    }
    FoodShortfalls breakdown;
    auto left = meal.shortage;
    const auto allocate = [&](FoodShortfallReason reason, Quantity cap) {
        const Quantity assigned(std::min(left.value(), cap.value()));
        if (assigned.value()) breakdown.emplace(reason, assigned);
        left = left.subtract(assigned);
    };
    allocate(FoodShortfallReason::ConsumptionChoice, e.edible_after_meal);
    if (left.value() > e.initial_gap.value()) {
        throw std::invalid_argument("unmet food after the meal exceeds the original market shortage");
    }
    if (!e.permitted_quote) {
        allocate(FoodShortfallReason::NoSeller, left);
        return breakdown;
    }
    allocate(FoodShortfallReason::CashShortage, e.initial_gap.subtract(e.affordable_with_all_cash));
    allocate(FoodShortfallReason::SearchLimit, e.blocked_by_search);
    allocate(FoodShortfallReason::PolicyChoice, e.blocked_by_policy);
    allocate(FoodShortfallReason::IdleSeller, e.blocked_by_idle_sellers);
    allocate(FoodShortfallReason::HandlingLimit, e.blocked_by_handling);
    allocate(FoodShortfallReason::StockShortage, e.unavailable_stock);
    if (left.value()) throw std::logic_error("food shortfall lacks a supported cause");
    return breakdown;
}

OperatingDayState observeOperations(std::uint64_t day, const OperatingDayState& before, Quantity activity,
    Quantity target, OperatingReason idle_reason) {
    checkDay(day, before.day);
    if (before.days_in_state < 0 || before.days_for_reason < 0 ||
        before.days_for_reason > before.days_in_state ||
        (before.status != OperatingStatus::Active && before.status != OperatingStatus::Idle)) {
        throw std::invalid_argument("invalid previous operating state");
    }
    const auto status = activity.value() ? OperatingStatus::Active : OperatingStatus::Idle;
    const auto reason = activity.value() ? OperatingReason::Plan : idle_reason;
    const auto missing = std::max<std::int64_t>(0, target.value() - activity.value());
    const bool same_state = status == before.status;
    const auto transition = same_state ? std::nullopt :
        std::optional<OperationTransition>(status == OperatingStatus::Active ? OperationTransition::Resumed :
                                                                              OperationTransition::WentIdle);
    return {before.business, day, status, reason, activity, Quantity(missing),
            same_state ? checkedAdd(before.days_in_state, 1) : 1,
            same_state && reason == before.reason ? checkedAdd(before.days_for_reason, 1) : 1, transition};
}

VillageCondition observeVillageCondition(std::uint64_t day, const VillageCondition& before, FoodTotals food) {
    checkDay(day, before.day);
    if (!food.required.value() || food.fulfilled.value() > food.required.value() ||
        before.consecutive_below_half < 0 || before.impaired != (before.consecutive_below_half >= 14)) {
        throw std::invalid_argument("invalid village food totals or previous condition");
    }
    const auto half = food.required.value() - food.required.value() / 2;
    const bool below = food.fulfilled.value() < half;
    const auto streak = below ? checkedAdd(before.consecutive_below_half, 1) : 0;
    const bool impaired = streak >= 14;
    const auto transition = impaired == before.impaired ? std::nullopt :
        std::optional<VillageConditionChange>(impaired ? VillageConditionChange::Impaired : VillageConditionChange::Recovered);
    return {day, streak, impaired, transition};
}

} // namespace economy::circulation

using namespace economy;
using namespace economy::circulation;

void RuntimeGoods::validateEconomicCycle(const EconomicCycle& cycle, std::uint64_t day,
    const std::set<ActorId>& businesses) const {
    if (cycle.day != day || cycle.result) throw std::invalid_argument("wrong economic observation day");
    const auto prior = service_.lastCommittedEconomy();
    const auto& village = cycle.previous_village;
    (void)observeVillageCondition(day, village, {Quantity(1), Quantity(1)});
    if (village.consecutive_below_half != (prior ? prior->below_half_streak : 0) ||
        village.impaired != (prior && prior->village_impaired) ||
        (prior && prior->operations.size() != cycle.businesses.size())) {
        throw std::invalid_argument("village condition does not match the previous committed day");
    }
    for (const auto& [actor, assessment] : cycle.businesses) {
        if (!businesses.count(actor) || assessment.previous.business != actor) {
            throw std::invalid_argument("unregistered business in economic observations");
        }
        const auto& previous = assessment.previous;
        (void)observeOperations(day, previous, Quantity(0), assessment.target, OperatingReason::Plan);
        if (!prior) {
            if (previous.status != OperatingStatus::Active || previous.reason != OperatingReason::Plan ||
                previous.activity.value() || previous.below_target.value() || previous.days_in_state ||
                previous.days_for_reason || previous.transition) {
                throw std::invalid_argument("invalid initial operating state");
            }
            continue;
        }
        const auto& durable = prior->operations.at(actor);
        if ((previous.status == OperatingStatus::Active) != durable.active || previous.reason != durable.reason ||
            !(previous.activity == durable.activity) || !(previous.below_target == durable.below_target) ||
            previous.days_in_state != durable.days_in_state || previous.days_for_reason != durable.days_for_reason ||
            previous.transition.has_value() != durable.resumed.has_value() ||
            (previous.transition && (*previous.transition == OperationTransition::Resumed) != *durable.resumed)) {
            throw std::invalid_argument("operating state does not match the previous committed day");
        }
    }
}

EconomyDay RuntimeGoods::observeEconomyDay(const EconomicCycle& cycle,
    const std::map<ActorId, FoodPurchases>& purchases, const std::map<ActorId, CompletedLifeDay>& meals,
    const HouseholdCycle& household, const std::map<ActorId, ProcurementResult>* procurement) const {
    if (cycle.day != day_ || purchases.size() != meals.size()) throw std::invalid_argument("incomplete economy day");
    EconomyDay result;
    std::map<ActorId, Quantity> activity;
    for (const auto& [actor, assessment] : cycle.businesses) activity.emplace(actor, Quantity(0));
    for (const auto& goods : service_.goodsHistory()) {
        if (goods.time.day != day_ || goods.kind != GoodsEntryKind::Production || isRetailer(goods.actor_id)) continue;
        const auto found = activity.find(goods.actor_id);
        if (found != activity.end()) found->second = found->second.add(goods.quantity);
    }
    for (const auto& trade : service_.trades()) {
        if (trade.time.day != day_) continue;
        for (auto actor : {trade.buyer, trade.seller}) {
            const auto found = activity.find(actor);
            if (found != activity.end() && isRetailer(actor)) found->second = found->second.add(trade.quantity);
        }
    }
    std::set<ActorId> employed;
    for (const auto& row : service_.laborHistory()) {
        if (row.time.day == day_ && row.kind == LaborEntryKind::Allocated && row.units.value()) employed.insert(row.employer);
    }
    std::map<ActorId, OperatingReason> rejected;
    for (const auto& row : service_.orderHistory()) {
        if (row.event.time.day != day_) continue;
        const auto actor = service_.intent(row.event.intent_id).actor;
        if (!activity.count(actor)) continue;
        switch (row.reason) {
            case SettlementReason::InsufficientFunds:
                rejected.insert_or_assign(actor, OperatingReason::Cash);
                break;
            case SettlementReason::InsufficientGoods:
                rejected.try_emplace(actor, isRetailer(actor) ? OperatingReason::Stock : OperatingReason::Materials);
                break;
            case SettlementReason::InsufficientLabor:
            case SettlementReason::LaborCapacityExceeded:
                rejected.try_emplace(actor, OperatingReason::Labor);
                break;
            case SettlementReason::HandlingLimit:
            case SettlementReason::ProductionLimit:
                rejected.try_emplace(actor, OperatingReason::Capacity);
                break;
            default: break;
        }
    }
    std::set<ActorId> stocked_retailers;
    for (const auto& quote : service_.publicQuotes(day_)) {
        if (quote.channel == TradeChannel::Retail && service_.saleableQuantity(quote.seller, quote.product).value()) {
            stocked_retailers.insert(quote.seller);
        }
    }
    for (const auto& [actor, assessment] : cycle.businesses) {
        auto reason = OperatingReason::Demand;
        if (assessment.target.value()) {
            const auto cause = rejected.find(actor);
            if (cause != rejected.end()) reason = cause->second;
            else if (!employed.count(actor)) reason = OperatingReason::Labor;
            else if (procurement && procurement->count(actor) && procurement->at(actor).blocked_operation) {
                reason = *procurement->at(actor).blocked_operation;
            }
            else if (isRetailer(actor)) reason = stocked_retailers.count(actor) ? OperatingReason::Demand : OperatingReason::Stock;
            else if (service_.hasProcessingProduction(actor)) reason = OperatingReason::Materials;
            else if (service_.hasPrimaryProduction(actor)) reason = OperatingReason::Capacity;
            else reason = OperatingReason::Plan;
        }
        result.operations.emplace(actor, observeOperations(day_, assessment.previous, activity.at(actor), assessment.target, reason));
    }
    std::vector<PersonDayState> days;
    for (const auto& [actor, data] : meals) {
        days.push_back(data.record);
        auto evidence = purchases.at(actor).evidence.value();
        for (const auto& [product, units] : household.settings.values().food_units) {
            const auto missing = data.record.shortage.subtract(evidence.edible_after_meal);
            evidence.edible_after_meal = evidence.edible_after_meal.add(
                cappedFoodCredit(service_.goodsBalance(actor, product), Quantity(units), missing));
        }
        result.shortage.emplace(actor, classifyFoodShortfall(data.record, evidence));
    }
    result.village = observeVillageCondition(day_, cycle.previous_village, summarizeFood(days));
    return result;
}

void RuntimeGoods::recordEconomicDay(const EconomyDay& result) {
    if (pending_economy_ || result.village.day != day_) throw std::logic_error("wrong pending economic day");
    const auto changed = result.village.transition
        ? std::optional<bool>(*result.village.transition == VillageConditionChange::Impaired) : std::nullopt;
    CommittedEconomyData frozen{result.shortage, {}, result.village.consecutive_below_half,
                                      result.village.impaired, changed};
    for (const auto& [actor, business] : result.operations) {
        if (business.business != actor || business.day != day_) throw std::logic_error("wrong day for business observation");
        const auto resumed = business.transition
            ? std::optional<bool>(*business.transition == OperationTransition::Resumed) : std::nullopt;
        frozen.operations.emplace(actor, CommittedOperationData{business.status == OperatingStatus::Active,
            business.reason, business.activity, business.below_target, business.days_in_state,
            business.days_for_reason, resumed});
    }
    pending_economy_.emplace(std::move(frozen));
}
