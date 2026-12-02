#pragma once

#include "market/quote.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <string_view>

namespace economy {

enum class JournalKind : std::uint8_t { Opening = 1, DayStarted, Command, Quote, DayCommitted, Decision };

enum class JournalStage {
    BeforeWrite, AfterFrameHeader, BeforeSync, AfterSync, BeforeStatePublish, AfterStatePublish
};

using JournalFaultProbe = std::function<void(JournalStage)>;

// A complete record may have survived even though the caller saw no result.
class JournalOutcomeUnknown : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct JournalEventTag {};
using JournalEventId = Id<JournalEventTag>;

struct JournalRecord {
    JournalEventId event_id;
    JournalKind kind;
    std::string payload;
};

struct CommittedLifeData {
    Quantity capacity_today;
    Quantity need;
    Quantity consumed;
    Quantity fulfilled;
    Quantity shortage;
    std::int64_t shortage_days;
    std::int64_t fasting_days;
    Quantity next_capacity;
    Quantity labor_base;
    Quantity labor_min;
};

enum class FoodShortfallReason {
    ConsumptionChoice, CashShortage, NoSeller, SearchLimit, PolicyChoice, IdleSeller, HandlingLimit, StockShortage
};

struct CommittedOperationData {
    bool active;
    OperatingReason reason;
    Quantity activity;
    Quantity below_target;
    std::int64_t days_in_state;
    std::int64_t days_for_reason;
    std::optional<bool> resumed; // false denotes a transition to idle
};

struct CommittedEconomyData {
    std::map<ActorId, std::map<FoodShortfallReason, Quantity>> shortfalls;
    std::map<ActorId, CommittedOperationData> operations;
    std::int64_t below_half_streak;
    bool village_impaired;
    std::optional<bool> changed_impairment; // true denotes the start of impairment
};

enum class DecisionTraceKind { Choice, Result, SearchEnd };

struct DecisionTrace {
    DecisionTraceKind kind;
    GameTime time;
    ActorId actor;
    std::string run_id;
    std::string decision_id;
    std::string input_hash;
    std::string candidate_id;
    std::string reason;
    std::string outcome;
    std::optional<CommandId> command;
};

struct NextQuoteData {
    ActorId seller;
    ProductId product;
    TradeChannel channel;
    Money price;
};

struct NextProductionData {
    std::string recipe;
    std::uint64_t version;
    Quantity target_batches;
    Quantity planned_batches;
    Money wages;
    Money materials;
    Money tools;
    Money purchases;
    Money reserve;
};

struct NextShopData {
    ProductId product;
    Quantity target_stock;
    Quantity labor_slots;
    Money wage_budget;
    Money stock_budget;
    Money reserve;
};

struct CommittedVillageData {
    std::uint64_t effective_day;
    std::vector<NextQuoteData> prices;
    std::map<ActorId, NextProductionData> plans;
    std::map<ActorId, NextShopData> shops{};
};

struct CommittedDayData {
    std::map<ProductId, Money> reference_prices;
    std::map<ActorId, Quantity> next_labor_capacity;
    std::map<ActorId, std::int64_t> satisfaction;
    std::map<ActorId, CommittedLifeData> life{};
    std::optional<CommittedEconomyData> economy = std::nullopt;
    std::optional<CommittedVillageData> village = std::nullopt;
};

struct JournalRecovery {
    std::uint64_t last_committed_day = 0;
    std::optional<std::uint64_t> incomplete_day;
    bool partial_tail = false;
    std::uint64_t records = 0;
    std::optional<CommittedDayData> last_day_data;
};

// A journal belongs to one writer. Creation is exclusive and never truncates
// files. Any ambiguous I/O error poisons the writer until a read-only recovery.
class SettlementJournal {
public:
    explicit SettlementJournal(const std::filesystem::path& path, JournalFaultProbe probe = {});
    ~SettlementJournal();

    SettlementJournal(const SettlementJournal&) = delete;
    SettlementJournal& operator=(const SettlementJournal&) = delete;

    void append(JournalKind kind, std::string_view payload);
    void publicationBoundary(JournalStage stage);

private:
    int fd_ = -1;
    std::uint64_t next_event_ = 1;
    bool stopped_ = false;
    JournalFaultProbe probe_;
};

// Stops at an incomplete final frame. Corrupt complete frames and invalid
// lengths/checksums are errors; inspection never changes the file.
class JournalReader {
public:
    explicit JournalReader(const std::filesystem::path& path);
    std::optional<JournalRecord> next();
    bool partialTail() const noexcept { return partial_tail_; }

private:
    std::ifstream stream_;
    std::uint64_t next_event_ = 1;
    bool ended_ = false;
    bool partial_tail_ = false;
};

} // namespace economy
