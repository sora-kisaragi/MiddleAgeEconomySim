#pragma once
#include "core/economy_types.h"

namespace economy {
enum class LaborDayAction { Advance, SetCapacity, Close, CompletePublicWork };
struct LaborSlot {
    ActorId worker;
    ActorId employer;
    std::uint64_t day;
    Quantity granted;
    Quantity remaining;
    Quantity consumed;
    Quantity expired;
    Money paid_wage;
};
enum class LaborEntryKind { Allocated, Consumed, Expired };
struct LaborEntry {
    CommandId command_id;
    GameTime time;
    LaborEntryKind kind;
    ActorId worker;
    ActorId employer;
    Quantity units;
    Money wage;
};
} // namespace economy
