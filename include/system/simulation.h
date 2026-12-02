#pragma once
#include <functional>
#include <vector>
#include "agent/person.h"
#include "agent/government.h"
#include "agent/loan_provider.h"
#include "market/business.h"
#include "market/market.h"
#include "system/trade_route.h"
#include "system/runtime_timeline.h"

enum class DailyPhase : unsigned int {
    DayStart = 1,
    Funding = 2,
    Employment = 3,
    PrimaryProduction = 4,
    RawMaterials = 5,
    Processing = 6,
    MerchantRestock = 7,
    HouseholdPurchases = 8,
    Meals = 9,
    Repayment = 10,
    Distribution = 11,
    DayEnd = 12
};

// Returns false on rejected settings or an interrupted day; callers must stop.
bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                 Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                 RuntimeTimeline* timeline = nullptr);

namespace economy::circulation {
struct EmploymentCycle;
struct PrimaryProductionCycle;
struct ProcurementCycle;
struct ProcessingCycle;
struct MerchantRestockCycle;
struct HouseholdCycle;
struct EconomicCycle;
}

struct CirculationDayStages {
    economy::circulation::EmploymentCycle* employment = nullptr;
    economy::circulation::PrimaryProductionCycle* primary = nullptr;
    economy::circulation::ProcurementCycle* procurement = nullptr;
    economy::circulation::ProcessingCycle* processing = nullptr;
    economy::circulation::MerchantRestockCycle* restock = nullptr;
    economy::circulation::HouseholdCycle* households = nullptr;
    economy::circulation::EconomicCycle* economic = nullptr;
    std::function<void()> funding{};
    std::function<void()> distribution{};
};

// Configured circulation stages share the same daily entry point and ledger.
bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                 Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                 RuntimeTimeline* timeline, economy::circulation::EmploymentCycle* employment);
bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                 Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                 RuntimeTimeline* timeline, CirculationDayStages circulation);
