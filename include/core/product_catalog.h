#pragma once

#include "core/economy_types.h"

namespace economy {

struct ProductSpec {
    std::string key;
    std::string label;
};

// Stable keys determine identity. Labels are aliases for the legacy market API.
inline std::map<std::string, ProductId> bindProductIds(const std::vector<ProductSpec>& specs) {
    std::vector<std::string> keys;
    keys.reserve(specs.size());
    for (const auto& spec : specs) keys.push_back(spec.key);

    const auto ids = assignStableIds<ProductTag>(std::move(keys));
    std::map<std::string, ProductId> aliases;
    for (const auto& spec : specs) {
        if (spec.label.empty() || !aliases.emplace(spec.label, ids.at(spec.key)).second) {
            throw std::invalid_argument("product labels must be nonempty and unique");
        }
    }
    return aliases;
}

} // namespace economy
