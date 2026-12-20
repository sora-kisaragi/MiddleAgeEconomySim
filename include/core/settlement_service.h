#pragma once

#include "core/actor_registry.h"
#include "market/loan.h"
#include "market/quote.h"
#include "market/purchase_intent.h"
#include "core/labor.h"
#include "core/fiscal.h"
#include "core/accounting.h"
#include "core/capital.h"
#include "core/settlement_journal.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace economy {

struct LoanOriginationCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // lender
    std::optional<ActorId> controller_person_id;
    ActorId borrower;
    Money principal;
    std::int64_t rate_basis_points;
    std::int64_t grace_days = 7;
};
struct LoanAccrualCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // accrues all this lender's contracts atomically
    std::optional<ActorId> controller_person_id;
};
struct LoanRepaymentCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // borrower; no third-party account may pay its debt
    std::optional<ActorId> controller_person_id;
};
enum class LoanEntryKind { Originated, InterestAccrued, InterestRepaid, PrincipalRepaid, WrittenOff, StateChanged };
struct LoanEntry {
    CommandId command_id;
    GameTime time;
    LoanId loan_id;
    LoanEntryKind kind;
    Money principal;
    Money interest_delta;
    std::optional<LoanState> state_before = std::nullopt;
    std::optional<LoanState> state_after = std::nullopt;
};

struct TradeCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // buyer
    std::optional<ActorId> controller_person_id;
    QuoteId quote_id;
    std::uint64_t price_version;
    Quantity quantity;
    Money max_payment;
    bool allow_partial = false;
};

struct FoodIntentCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    Quantity target_need;
    Money budget;
    Quantity max_units;
};
struct ProductIntentCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    Quantity target_need;
    Money budget;
    Quantity max_units;
    ProductId product;
};
struct PurchaseOrderCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    QuoteId quote_id;
    std::uint64_t price_version;
    Quantity quantity;
    Money max_payment;
    bool allow_partial;
    IntentId intent_id;
    std::uint64_t intent_version;
};
struct CancelPurchaseOrderCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    OrderId order_id;
};

struct CapitalCommand {
    CommandId command_id;std::string request_hash;std::uint64_t expected_state_version;
    GameTime time;ActorId actor_id;std::optional<ActorId> controller_person_id;
    ActorId business;Money amount;CapitalAction action=CapitalAction::Contribute;
};
struct BusinessFinanceCommand {
    CommandId command_id;std::string request_hash;std::uint64_t expected_state_version;
    GameTime time;ActorId actor_id;std::optional<ActorId> controller_person_id;
    Money working_reserve;
};
// Phase11 distribution with ownership, profit, cash, reserve and due-debt authorization.
struct IncomePaymentCommand {
    CommandId command_id;std::string request_hash;std::uint64_t expected_state_version;
    GameTime time;ActorId actor_id;std::optional<ActorId> controller_person_id;
    ActorId recipient;Money gross;
};
struct GovernmentBudgetCommand {
    CommandId command_id;std::string request_hash;std::uint64_t expected_state_version;
    GameTime time;ActorId actor_id;std::optional<ActorId> controller_person_id;
    Money daily_limit;std::vector<SpendingRequest> requests;
};
struct GovernmentSpendCommand {
    CommandId command_id;std::string request_hash;std::uint64_t expected_state_version;
    GameTime time;ActorId actor_id;std::optional<ActorId> controller_person_id;
};
struct LaborDayCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // government, used by trusted simulation driver
    std::optional<ActorId> controller_person_id;
    LaborDayAction action;
    std::map<ActorId,Quantity> capacities;
};
struct EmploymentCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id; // employer business or government
    std::optional<ActorId> controller_person_id;
    ActorId worker;
    Quantity units;
    Money wage;
};

struct CashPayment {
    AccountId account_id;
    Money amount;
};

enum class ToolState { Stored, Equipped, Disposed };
struct ToolRecord {
    ToolId id;
    ActorId owner;
    ProductId product;
    Quantity initial_durability;
    Quantity remaining_durability;
    Money book_value;
    ToolState state = ToolState::Stored;
};
struct ToolDefinition {
    Quantity durability;
};
enum class ToolAction { Equip, Store, Wear };
struct ToolCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    ToolId tool_id;
    ToolAction action;
    Quantity wear{0};
};
enum class ToolEntryKind { Created, Equipped, Stored, Transferred, Worn, Broken };
struct ToolEntry {
    CommandId command_id;
    GameTime time;
    ToolId tool_id;
    ToolEntryKind kind;
    ActorId owner_before;
    ActorId owner_after;
    Quantity durability_before;
    Quantity durability_after;
};

// Retained legacy payload for source compatibility; cash execution rejects it.
// All paid ownership changes must reference an immutable Quote through TradeCommand.
struct PaidGoods {
    ActorId seller;
    ProductId product;
    Quantity quantity;
};

// Identity and request_hash are supplied by the trusted simulation driver.
// Full payload equality is also checked, so reusing a hash cannot hide changes.
struct CashTransferCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    AccountId source_account;
    std::vector<CashPayment> payments;
    std::optional<PaidGoods> goods = std::nullopt;
};

struct ProcessingRecipe {
    std::map<ProductId, Quantity> inputs;
    std::map<ProductId, Quantity> outputs;
    Quantity labor_per_batch{0};
};

struct DatedProductionRule {
    std::string recipe;
    ProductId product;
    ProductId tool_product;
    Quantity daily_batches;
    Quantity units_per_batch;
    Quantity labor_per_manual_batch;
    Quantity labor_per_assisted_batch;
    Quantity wear_per_batch;
    std::uint64_t initial_usable_day;
    std::uint64_t acquisition_delay;
};

using PrimaryProductionRule = DatedProductionRule;

struct DatedProductionPlan {
    std::string recipe;
    Quantity batches{0};
    Quantity labor{0};
    Quantity output{0};
    std::map<ToolId, Quantity> tool_wear;
    Quantity remaining_natural_capacity{0};
    Quantity remaining_material_capacity{0};
};

using PrimaryProductionPlan = DatedProductionPlan;

struct PlannedProductionCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    std::string recipe;
    Quantity batches;
    Quantity labor;
    std::vector<ToolId> tools;
};

using PrimaryProductionCommand = PlannedProductionCommand;

struct DatedQuantityLimit {
    std::uint64_t first_day, last_day;
    Quantity normal, during;

    Quantity at(std::uint64_t day) const noexcept {
        return day >= first_day && day <= last_day ? during : normal;
    }
};

// Trusted, immutable configuration and opening inventory/labor for this
// development path. It is not a mirror of legacy Business.stock.
struct GoodsSetup {
    std::set<ProductId> products;
    std::map<std::string, ProcessingRecipe> recipes;
    std::map<std::pair<ActorId, ProductId>, Quantity> balances;
    std::map<ActorId, Quantity> labor;
    std::map<ProductId, ToolDefinition> tool_products;
    std::vector<ToolRecord> tools;
    std::map<ProductId,Quantity> food_units;
    std::map<ActorId,Quantity> worker_capacity; // optional explicit Day1 owner-work bootstrap
    std::map<std::pair<ActorId,ProductId>,Money> book_values; // non-tool opening inventory, default 0
    std::map<ToolId,ToolWearBasis> tool_wear_bases; // required for opening used tools with nonzero value
    std::map<ActorId,Money> working_reserves; // trusted opening finance policy, persists until next day plan
    std::map<ActorId, PrimaryProductionRule> primary_production{};
    std::map<ActorId, DatedProductionRule> processing_production{};
    std::map<ActorId, Quantity> merchant_units_per_labor{};
    bool require_village_checkpoints = false;
    std::string configuration_fingerprint{};
    std::optional<DatedQuantityLimit> food_need_window{};
    std::map<ActorId, DatedQuantityLimit> production_windows{};
};

struct GoodsProcessingCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    std::string recipe_id;
    Quantity batches;
};

// Only trusted simulation drivers issue these commands. Production coefficients
// and phase scheduling belong to the driver, not a decision policy.
enum class GoodsFlowKind { Production, Transfer, Consumption, Disposal };
struct GoodsFlowCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    GoodsFlowKind kind;
    ProductId product_id;
    Quantity quantity;
    std::optional<ActorId> recipient;
    Quantity labor_required{1}; // trusted batch coefficient, used only for production
};

struct FoodConsumptionCommand {
    CommandId command_id;
    std::string request_hash;
    std::uint64_t expected_state_version;
    GameTime time;
    ActorId actor_id;
    std::optional<ActorId> controller_person_id;
    std::map<ProductId, Quantity> portions;
};

enum class GoodsEntryKind { Production, Receipt, Delivery, Input, Consumption, Disposal };
struct GoodsEntry {
    CommandId command_id;
    GameTime time;
    ActorId actor_id;
    ProductId product_id;
    GoodsEntryKind kind;
    Quantity quantity;
};

enum class SettlementStatus { Succeeded, PartiallySucceeded, Rejected };
enum class SettlementReason {
    None, IdConflict, InvalidRequest, InvalidTime, StaleState,
    InvalidReference, Unauthorized, InactiveActor, InsufficientFunds,
    AmountOverflow, VersionOverflow, InsufficientGoods, InsufficientLabor,
    ToolUnavailable, UsedTool, LoanNotDue, BorrowingRestricted,
    ExpiredQuote, StaleQuote, SelfTrade, TradeFlowNotAllowed,
    IntentLimit, StaleIntent, ExpiredIntent, IntentRequired, OrderClosed,
    LaborCapacityExceeded, LaborDayClosed, CapitalReturnDisabled, DistributionLimit, OutstandingDueDebt, DistributionAlreadyDone, ProductionLimit, HandlingLimit
};

struct SettlementResult {
    CommandId command_id;
    SettlementStatus status;
    SettlementReason reason;
    std::uint64_t version_before;
    std::uint64_t version_after;
    Money amount;
    std::optional<LoanId> loan_id = std::nullopt;
    Quantity filled_quantity{0};
    std::optional<IntentId> intent_id = std::nullopt;
    std::optional<OrderId> order_id = std::nullopt;
    std::uint64_t intent_version = 0;
};

struct MerchantHandling {
    Quantity handled;
    Quantity labor_used;
    Quantity remaining;
};

struct PurchaseOrderHistoryEntry {
    PurchaseOrderEvent event;
    SettlementReason reason;
};

// Test-only fault injection at candidate mutation and publication boundaries.
// A probe must not mutate the registry or call execute recursively.
enum class SettlementStage { AfterDebit, AfterCredit, BeforePublish, AfterInput, AfterOutput, AfterAccounting };
using SettlementFaultProbe = std::function<void(SettlementStage)>;

// Single-writer, in-memory command boundary. Registry lifetime must exceed the
// service's; a trusted driver owns both and can add/close actors between calls.
// Cash is the sole runtime balance. Agent.money is Day 0 input, never a mirror.
class SettlementService {
public:
    SettlementService(const ActorRegistry& registry,
                      const std::map<AccountId, Money>& initial_cash,
                      SettlementFaultProbe fault_probe = {},
                      GoodsSetup goods = {}, FiscalSetup fiscal = {});
    ~SettlementService();

    // Attach before the first quote or command. A durable run has explicit day
    // boundaries and the same immutable opening configuration on replay.
    void startJournal(std::shared_ptr<SettlementJournal> journal, const std::string& scenario);
    void beginDay(std::uint64_t day);
    void commitDay(std::uint64_t day, CommittedDayData data = {});
    const CommittedDayData& lastCommittedData() const { return journal_last_data_.value(); }
    std::uint64_t lastCommittedDay() const noexcept { return journal_last_day_; }
    std::optional<std::uint64_t> openDay() const noexcept { return journal_open_day_; }
    std::optional<CommittedLifeData> lastCommittedLife(ActorId person) const {
        if (!journal_last_data_) return std::nullopt;
        const auto found = journal_last_data_->life.find(person);
        if (found == journal_last_data_->life.end()) return std::nullopt;
        return found->second;
    }
    const CommittedEconomyData* lastCommittedEconomy() const noexcept {
        return journal_last_data_ && journal_last_data_->economy ? &*journal_last_data_->economy : nullptr;
    }
    void journalDayStarted(std::uint64_t day);
    void journalDayCommitted(std::uint64_t day, CommittedDayData data = {});
    JournalRecovery recoverJournal(JournalReader& reader, const std::string& scenario);
    bool hasUnresolvedDecision() const noexcept { return !pending_decisions_.empty(); }
    void recordDecisionTrace(DecisionTrace trace);
    std::vector<DecisionTrace> committedDecisionDay(std::uint64_t day) const;
    std::vector<DecisionTrace> decisionTraces(bool committed_only = true) const;

    // Economic rejections are saved once. Calculation/allocation exceptions
    // propagate without publishing assets or the command result.
    SettlementResult execute(const CashTransferCommand& command);
    SettlementResult execute(const GoodsProcessingCommand& command);
    SettlementResult execute(const PlannedProductionCommand& command);
    bool hasPrimaryProduction(ActorId actor) const noexcept { return goods_setup_.primary_production.count(actor) != 0; }
    const PrimaryProductionRule& primaryProductionRule(ActorId actor) const { return goods_setup_.primary_production.at(actor); }
    PrimaryProductionPlan planPrimaryProduction(ActorId actor, std::uint64_t day, Quantity desired) const;
    bool hasProcessingProduction(ActorId actor) const noexcept { return goods_setup_.processing_production.count(actor) != 0; }
    const DatedProductionRule& processingProductionRule(ActorId actor) const { return goods_setup_.processing_production.at(actor); }
    DatedProductionPlan planProcessingProduction(ActorId actor, std::uint64_t day, Quantity desired) const;
    std::optional<Quantity> scheduledFoodNeed(std::uint64_t day) const noexcept {
        const auto& window = goods_setup_.food_need_window;
        return window ? std::optional<Quantity>(window->at(day)) : std::nullopt;
    }
    std::vector<ToolRecord> productionTools(ActorId actor, ProductId tool_product, std::uint64_t day,
                                            std::uint64_t initial_usable_day, std::uint64_t acquisition_delay) const;

    SettlementResult execute(const GoodsFlowCommand& command);
    SettlementResult execute(const FoodConsumptionCommand& command);
    SettlementResult execute(const ToolCommand& command);
    SettlementResult execute(const LoanOriginationCommand& command);
    SettlementResult execute(const LoanAccrualCommand& command);
    SettlementResult execute(const LoanRepaymentCommand& command);
    SettlementResult execute(const TradeCommand& command);
    // Trusted driver's price publication. Metadata publication does not change
    // asset stateVersion or consume economic CommandIds; quotes are immutable.
    Quote publishQuote(ActorId seller, ProductId product, Money unit_price,
                       std::uint64_t day, std::uint64_t price_version,
                       TradeChannel channel, std::optional<StoreId> store = {});
    Quote quote(QuoteId id) const;
    std::vector<Quote> publicQuotes(std::uint64_t day) const;
    bool usesRegistry(const ActorRegistry& registry) const noexcept { return &registry_ == &registry; }
    const std::set<ProductId>& productCatalog() const noexcept { return goods_setup_.products; }
    bool isFoodProduct(ProductId product) const noexcept { return goods_setup_.food_units.count(product) != 0; }
    std::optional<Quantity> foodUnitValue(ProductId product) const;
    Quantity saleableQuantity(ActorId seller, ProductId product) const;
    std::optional<MerchantHandling> merchantHandling(ActorId owner, std::uint64_t day) const;
    std::optional<Quote> findQuote(ActorId seller, ProductId product,
                                   std::uint64_t day, TradeChannel channel) const;
    std::vector<TradeRecord> trades() const;
    std::vector<TradeRecord> recentTrades(std::uint64_t first_day) const;
    SettlementResult execute(const FoodIntentCommand& command);
    SettlementResult execute(const ProductIntentCommand& command);
    SettlementResult execute(const PurchaseOrderCommand& command);
    SettlementResult execute(const CancelPurchaseOrderCommand& command);
    PurchaseIntent intent(IntentId id) const;
    PurchaseOrder order(OrderId id) const;
    std::optional<PurchaseIntent> foodIntent(ActorId actor,std::uint64_t day) const;
    std::optional<PurchaseIntent> productIntent(ActorId actor,std::uint64_t day,ProductId product) const;
    Quantity foodDemand(IntentId id) const;
    Quantity productDemand(ProductId product,std::uint64_t day) const;
    std::vector<PurchaseOrderHistoryEntry> orderHistory() const;
    // Forecasts traverse newest first and stop at the first earlier entry,
    // including when a rejected command carried an older date.
    std::vector<PurchaseOrderHistoryEntry> recentOrderHistory(std::uint64_t first_day) const;
    SettlementResult execute(const CapitalCommand& command);
    SettlementResult execute(const BusinessFinanceCommand& command);
    Money paidInCapital(ActorId business) const;
    Money workingReserve(ActorId business) const;
    Money distributionLimit(ActorId business,std::uint64_t day) const;
    std::vector<CapitalEntry> capitalHistory() const;
    SettlementResult execute(const IncomePaymentCommand& command);
    SettlementResult execute(const GovernmentBudgetCommand& command);
    SettlementResult execute(const GovernmentSpendCommand& command);
    IncomeTaxState incomeTax(ActorId person) const;
    std::int64_t taxBasisPoints() const noexcept { return fiscal_setup_.tax_basis_points; }
    std::vector<IncomeEntry> incomeHistory() const;
    std::vector<IncomeEntry> recentIncome(std::uint64_t first_day) const;
    std::vector<SpendingEntry> spendingHistory() const;
    std::optional<GovernmentBudget> governmentBudget(std::uint64_t day) const;
    SettlementResult execute(const LaborDayCommand& command);
    SettlementResult execute(const EmploymentCommand& command);
    std::vector<LaborSlot> laborSlots() const;
    std::vector<LaborEntry> laborHistory() const;
    std::vector<LaborEntry> recentLabor(std::uint64_t first_day) const;
    Quantity remainingCapacity(ActorId worker) const;
    std::optional<Quantity> laborCapacity(ActorId worker, std::uint64_t day) const;
    LoanRecord loan(LoanId id) const;
    std::vector<LoanRecord> loans() const;
    std::vector<LoanEntry> loanHistory() const;
    ToolRecord tool(ToolId id) const;
    std::vector<ToolRecord> tools() const;
    std::vector<ToolEntry> toolHistory() const;
    Money toolBookValue(ActorId actor, ProductId product) const;
    // Snapshot by value: callers cannot alter committed entries.
    std::vector<GoodsEntry> goodsHistory() const;

    Quantity goodsBalance(ActorId actor, ProductId product) const;
    Quantity availableLabor(ActorId actor) const;

    Money inventoryBookValue(ActorId actor,ProductId product) const;
    AccountingTotals accounting(ActorId actor) const;
    std::vector<AccountingEntry> accountingHistory() const;
    std::vector<CostEntry> costHistory() const;
    std::int64_t netCashFlow(ActorId actor) const;
    Money balance(AccountId account) const;
    Money totalCash() const;
    bool auditConservation() const;
    std::uint64_t stateVersion() const noexcept;
    std::size_t processedCount() const noexcept;
    std::optional<SettlementResult> result(CommandId id) const;

private:
    Quantity availableProductionCapacity(ActorId actor, std::uint64_t day, const DatedProductionRule& rule) const;
    DatedProductionPlan planDatedProduction(ActorId actor, std::uint64_t day, unsigned phase,
        Quantity desired, const DatedProductionRule& rule) const;
    struct State;
    struct ProcessedCommands;
    const ActorRegistry& registry_;
    std::unique_ptr<State> state_;
    std::unique_ptr<ProcessedCommands> processed_;
    SettlementFaultProbe fault_probe_;
    const GoodsSetup goods_setup_;
    const FiscalSetup fiscal_setup_;
    bool executing_ = false;
    std::shared_ptr<SettlementJournal> journal_;
    const JournalRecord* replay_record_ = nullptr;
    bool replay_matched_ = false;
    std::optional<std::uint64_t> journal_open_day_;
    std::uint64_t journal_last_day_ = 0;
    std::optional<CommittedDayData> journal_last_data_;
    std::string journal_registry_;
    std::shared_ptr<const ActorRegistry::MetadataVersion> journal_registry_version_;
    std::map<std::string, DecisionTrace> pending_decisions_;
    std::vector<DecisionTrace> decision_traces_;

    std::string journalRegistryMetadata() const;
    std::string openingJournalPayload(const std::string& scenario) const;
    void appendJournal(JournalKind kind, const std::string& payload);
    void requireJournalDay(std::uint64_t day) const;
    void publishJournalCommand(const State& next, const ProcessedCommands& prepared, CommandId id);
    void beforeStatePublish();
    void afterStatePublish();

    void applyAccounting(State& candidate,CommandId command_id,const GameTime& time);
    void probe(SettlementStage stage) const;
    template <typename Command>
    SettlementResult executeCommand(const Command& command);
};

} // namespace economy
