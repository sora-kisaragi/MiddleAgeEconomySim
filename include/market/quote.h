#pragma once
#include "core/economy_types.h"

namespace economy {

// Store registration identifies a retail merchant; other businesses are
// producers. ProducerInput also allows a producer to replenish from a merchant.
enum class TradeChannel { Retail, Wholesale, ProducerInput };
struct Quote {
    QuoteId id;
    ActorId seller;
    ProductId product;
    Money unit_price;
    std::uint64_t day;
    std::uint64_t price_version;
    TradeChannel channel;
    std::optional<StoreId> store;
};
struct TradeRecord {
    EventId id;
    CommandId command_id;
    GameTime time;
    QuoteId quote_id;
    ActorId buyer;
    ActorId seller;
    ProductId product;
    Quantity quantity;
    Money unit_price;
    Money amount;
    std::vector<ToolId> tool_ids;
    std::optional<IntentId> intent_id = std::nullopt;
    std::optional<OrderId> order_id = std::nullopt;
};

} // namespace economy
