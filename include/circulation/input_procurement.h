#pragma once

#include "circulation/production_plan.h"
#include "core/settlement_service.h"

namespace economy::circulation {

struct ProcurementQuote {
    ActorId seller;
    ProductId product;
    Money price;
    std::uint64_t version;
};

struct ProcurementPlan {
    BusinessPlan operation;
    Quantity replacement_tools{0};
};

struct ProcurementResult {
    Quantity batches_with_labor{0};
    Quantity planned_batches{0};
    Quantity batches_with_materials{0};
    Money material_spending{0};
    Money tool_spending{0};
    std::map<ProductId, IntentId> intents{};
    std::size_t orders = 0;
    bool search_limit_reached = false;
    std::optional<OperatingReason> blocked_operation;
};

struct PrimaryInputSupplyRow {
    ActorId seller;
    ProductId product;
    Quantity capacity_offer; // unadjusted capacity estimate
    Quantity planning_offer; // synthetic planning quantity, not a reservation
    Money planning_unit_price;
    Quantity planned_output;
    Quantity opening_stock;
    Quantity actual_output{0};
    Quantity available_before_procurement{0};
    Quantity sold{0};
};

struct PrimaryInputSupplyObservation {
    std::vector<PrimaryInputSupplyRow> sellers;
    bool procurement_completed = false;
};

struct ProcurementCycle {
    std::uint64_t day;
    std::string run_id;
    std::string config_hash;
    const ValidatedSettings& settings;
    std::size_t maximum_orders_per_business;
    std::vector<ProcurementQuote> quotes;
    std::map<ActorId, ProcurementPlan> plans;
    std::map<ActorId, ProcurementResult> results{};
    std::optional<PrimaryInputSupplyObservation> supply_observation{};
};

} // namespace economy::circulation
