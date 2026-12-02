#include "system/simulation.h"

// Exercise main's response to a failed simulation day without changing production inputs.
bool simulateDay(std::vector<Person>&, std::vector<Business>&, Market&,
                 Government&, LoanProvider&, std::vector<TradeRoute>&, RuntimeTimeline*) {
    return false;
}
