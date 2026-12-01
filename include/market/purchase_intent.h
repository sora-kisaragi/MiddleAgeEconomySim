#pragma once
#include "core/economy_types.h"

namespace economy {

struct PurchaseIntent {
    IntentId id;
    ActorId actor;
    std::uint64_t day;
    Quantity target_need;
    Quantity held_credit;
    Quantity required_purchase;
    Money initial_budget;
    Quantity max_units;
    Quantity fulfilled{0};
    Quantity purchased_units{0};
    Money spent{0};
    std::uint64_t revision=1;
    std::map<ProductId,Quantity> purchases;
    std::optional<OrderId> current_plan;
    std::optional<ProductId> target_product; // null = common food equivalents
    Quantity remainingNeed() const { return required_purchase.subtract(fulfilled); }
    Quantity remainingUnits() const { return max_units.subtract(purchased_units); }
    Money remainingBudget() const { return initial_budget.subtract(spent); }
};
enum class PurchaseOrderState { Filled, PartiallyFilled, Rejected, Cancelled, Replaced };
struct PurchaseOrder {
    OrderId id;
    IntentId intent_id;
    QuoteId quote_id;
    Quantity requested_quantity;
    Quantity filled_quantity;
    Quantity unfilled_quantity;
    Quantity planned_quantity;
    Quantity cancelled_quantity;
    Money amount;
    PurchaseOrderState state;
    // Detailed economic rejection is also retained in the command result.
};
struct PurchaseOrderEvent {
    CommandId command_id;
    GameTime time;
    IntentId intent_id;
    OrderId order_id;
    PurchaseOrderState state;
    std::uint64_t revision;
    Quantity quantity;
    Money amount;
    // SettlementReason is stored below in the service's typed event wrapper.
};

inline std::int64_t foodQuantityCeiling(Quantity food,Quantity per_unit) {
    if(!per_unit.value()) throw std::invalid_argument("zero food conversion");
    return food.value()/per_unit.value()+(food.value()%per_unit.value()!=0);
}
inline Quantity cappedFoodCredit(Quantity units,Quantity per_unit,Quantity remaining) {
    // The last indivisible unit transfers whole; only credited fulfillment caps.
    if(units.value()>=foodQuantityCeiling(remaining,per_unit)) return remaining;
    return units.multiply(per_unit.value());
}

} // namespace economy
