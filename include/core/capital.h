#pragma once
#include "core/economy_types.h"
namespace economy {
enum class CapitalAction { Contribute, Return };
struct CapitalEntry {
    CommandId command_id;GameTime time;ActorId owner;ActorId business;Money amount;Money paid_in_capital;
};
}
