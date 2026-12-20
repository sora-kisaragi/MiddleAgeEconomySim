#include "core/settlement_service.h"
#include "circulation/settings.h"
#include "decision/decision_contract.h"
#include "journal_wire.h"
#include "settlement_history.h"
#include "settlement_record_pages.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>
#include <variant>
#include <type_traits>
#include <tuple>

namespace economy {
namespace {
bool sameRequest(const CashTransferCommand& lhs, const CashTransferCommand& rhs) {
    if (lhs.request_hash != rhs.request_hash ||
        lhs.expected_state_version != rhs.expected_state_version ||
        !(lhs.time == rhs.time) || lhs.actor_id != rhs.actor_id ||
        lhs.controller_person_id != rhs.controller_person_id ||
        lhs.source_account != rhs.source_account ||
        lhs.payments.size() != rhs.payments.size()) {
        return false;
    }
    if (lhs.goods.has_value() != rhs.goods.has_value()) return false;
    if (lhs.goods && (lhs.goods->seller != rhs.goods->seller ||
        lhs.goods->product != rhs.goods->product || !(lhs.goods->quantity == rhs.goods->quantity))) return false;
    for (std::size_t i = 0; i < lhs.payments.size(); ++i) {
        if (lhs.payments[i].account_id != rhs.payments[i].account_id ||
            !(lhs.payments[i].amount == rhs.payments[i].amount)) {
            return false;
        }
    }
    return true;
}

bool sameRequest(const GoodsProcessingCommand& lhs, const GoodsProcessingCommand& rhs) {
    return lhs.request_hash == rhs.request_hash &&
        lhs.expected_state_version == rhs.expected_state_version && lhs.time == rhs.time &&
        lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.recipe_id == rhs.recipe_id && lhs.batches == rhs.batches;
}

bool sameRequest(const PlannedProductionCommand& lhs, const PlannedProductionCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.recipe == rhs.recipe && lhs.batches == rhs.batches && lhs.labor == rhs.labor && lhs.tools == rhs.tools;
}

bool sameRequest(const FoodConsumptionCommand& lhs, const FoodConsumptionCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.portions == rhs.portions;
}

bool sameRequest(const GoodsFlowCommand& lhs, const GoodsFlowCommand& rhs) {
    return lhs.request_hash == rhs.request_hash &&
        lhs.expected_state_version == rhs.expected_state_version && lhs.time == rhs.time &&
        lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.kind == rhs.kind && lhs.product_id == rhs.product_id &&
        lhs.quantity == rhs.quantity && lhs.recipient == rhs.recipient && lhs.labor_required == rhs.labor_required;
}

bool sameRequest(const ToolCommand& lhs, const ToolCommand& rhs) {
    return lhs.request_hash == rhs.request_hash &&
        lhs.expected_state_version == rhs.expected_state_version && lhs.time == rhs.time &&
        lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.tool_id == rhs.tool_id && lhs.action == rhs.action && lhs.wear == rhs.wear;
}

bool sameRequest(const LoanOriginationCommand& lhs, const LoanOriginationCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.borrower == rhs.borrower && lhs.principal == rhs.principal && lhs.rate_basis_points == rhs.rate_basis_points &&
        lhs.grace_days == rhs.grace_days;
}
bool sameRequest(const LoanAccrualCommand& lhs, const LoanAccrualCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id;
}

bool sameRequest(const LoanRepaymentCommand& lhs, const LoanRepaymentCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id;
}

bool sameRequest(const TradeCommand& lhs, const TradeCommand& rhs) {
    return lhs.request_hash == rhs.request_hash && lhs.expected_state_version == rhs.expected_state_version &&
        lhs.time == rhs.time && lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.quote_id == rhs.quote_id && lhs.price_version == rhs.price_version && lhs.quantity == rhs.quantity &&
        lhs.max_payment == rhs.max_payment && lhs.allow_partial == rhs.allow_partial;
}

bool sameRequest(const FoodIntentCommand& a,const FoodIntentCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.target_need==b.target_need &&
        a.budget==b.budget && a.max_units==b.max_units;
}
bool sameRequest(const ProductIntentCommand& a,const ProductIntentCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.target_need==b.target_need &&
        a.budget==b.budget && a.max_units==b.max_units && a.product==b.product;
}
bool sameRequest(const PurchaseOrderCommand& a,const PurchaseOrderCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.quote_id==b.quote_id &&
        a.price_version==b.price_version && a.quantity==b.quantity && a.max_payment==b.max_payment &&
        a.allow_partial==b.allow_partial && a.intent_id==b.intent_id && a.intent_version==b.intent_version;
}
bool sameRequest(const CancelPurchaseOrderCommand& a,const CancelPurchaseOrderCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.order_id==b.order_id;
}

bool sameRequest(const CapitalCommand& a,const CapitalCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.business==b.business && a.amount==b.amount && a.action==b.action;
}
bool sameRequest(const BusinessFinanceCommand& a,const BusinessFinanceCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.working_reserve==b.working_reserve;
}
bool sameRequest(const IncomePaymentCommand& a,const IncomePaymentCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.recipient==b.recipient && a.gross==b.gross;
}
bool sameRequest(const GovernmentBudgetCommand& a,const GovernmentBudgetCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.daily_limit==b.daily_limit && a.requests==b.requests;
}
bool sameRequest(const GovernmentSpendCommand& a,const GovernmentSpendCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id;
}

bool sameRequest(const LaborDayCommand& a,const LaborDayCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.action==b.action && a.capacities==b.capacities;
}
bool sameRequest(const EmploymentCommand& a,const EmploymentCommand& b) {
    return a.request_hash==b.request_hash && a.expected_state_version==b.expected_state_version && a.time==b.time &&
        a.actor_id==b.actor_id && a.controller_person_id==b.controller_person_id && a.worker==b.worker &&
        a.units==b.units && a.wage==b.wage;
}

bool validRequestHash(const std::string& hash) {
    return hash.size() == 64 && std::all_of(hash.begin(), hash.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool follows(const GameTime& next, const GameTime& previous) {
    if (next.day != previous.day) return next.day > previous.day;
    return next.phase >= previous.phase &&
           next.sequence_in_day > previous.sequence_in_day;
}

struct ExecutionGuard {
    bool& executing;
    explicit ExecutionGuard(bool& value) : executing(value) {
        if (executing) throw std::logic_error("settlement execution is not reentrant");
        executing = true;
    }
    ~ExecutionGuard() { executing = false; }
};
} // namespace

struct SettlementService::ProcessedCommands {
    // Command alternatives are numbered in this order in journal format v1.
    using Command = std::variant<CashTransferCommand, GoodsProcessingCommand, GoodsFlowCommand, ToolCommand, LoanOriginationCommand, LoanAccrualCommand, LoanRepaymentCommand, TradeCommand, FoodIntentCommand, ProductIntentCommand, PurchaseOrderCommand, CancelPurchaseOrderCommand, LaborDayCommand, EmploymentCommand, IncomePaymentCommand, GovernmentBudgetCommand, GovernmentSpendCommand, CapitalCommand, BusinessFinanceCommand, PlannedProductionCommand, FoodConsumptionCommand>;
    struct Record {
        Command command;
        SettlementResult result;
    };
    std::map<CommandId, Record> values;
};

struct SettlementService::State {
    std::map<AccountId, Money> cash;
    std::map<AccountId,Money> opening_cash;
    std::map<std::pair<ActorId,ProductId>,Money> inventory_cost;
    std::map<ToolId,ToolWearBasis> tool_wear_bases;
    std::map<ActorId,AccountingTotals> accounting_totals;
    SettlementHistory<AccountingEntry> accounting_history;
    SettlementHistory<CostEntry> cost_history;
    std::map<ActorId,Money> additional_capital,working_reserves;
    std::map<std::pair<std::uint64_t,ActorId>,Money> finance_days;
    std::set<std::pair<std::uint64_t,ActorId>> distributed_days;
    SettlementHistory<CapitalEntry> capital_history;
    std::map<std::pair<ActorId, ProductId>, Quantity> goods;
    SettlementRecordPages<std::tuple<std::uint64_t,ActorId,ActorId>,LaborSlot,SettlementDatePage> labor_slots;
    std::map<std::pair<std::uint64_t, ActorId>, Quantity> handling;
    SettlementRecordPages<std::pair<std::uint64_t,ActorId>,Quantity,SettlementDatePage> capacities;
    SettlementHistory<LaborEntry> labor_history;
    std::map<ActorId,IncomeTaxState> income_tax;
    SettlementHistory<IncomeEntry> income_history;
    std::map<std::uint64_t,GovernmentBudget> government_budgets;
    std::map<std::uint64_t,Money> government_opening_cash;
    SettlementHistory<SpendingEntry> spending_history;
    std::uint64_t labor_day=0;
    bool labor_initialized=false,labor_closed=false;

    Quantity laborFor(ActorId employer) const {
        Quantity sum(0);
        if(labor_closed || !labor_initialized) return sum;
        for (const auto& row : labor_slots.page(labor_day)) if(row.second.employer==employer)
            sum=sum.add(row.second.remaining);
        return sum;
    }
    Quantity grantedTo(ActorId worker) const {
        Quantity sum(0);
        const auto& slots = labor_slots.page(labor_day);
        const auto first = slots.lower_bound({labor_day, worker, ActorId(1)});
        for (auto it = first; it != slots.end() && std::get<1>(it->first) == worker; ++it) {
            sum = sum.add(it->second.granted);
        }
        return sum;
    }
    Quantity capacityLeft(ActorId worker) const {
        if(labor_closed || !labor_initialized) return Quantity(0);
        const auto* found = capacities.find({labor_day,worker});
        return found ? found->subtract(grantedTo(worker)) : Quantity(0);
    }
    SettlementHistory<GoodsEntry> goods_history;
    std::map<ToolId, ToolRecord> tools;
    SettlementHistory<ToolEntry> tool_history;
    std::uint64_t next_tool = 1;
    std::map<LoanId, LoanRecord> loans;
    SettlementHistory<LoanEntry> loan_history;
    std::uint64_t next_loan = 1;
    std::map<QuoteId, Quote> quotes;
    std::map<std::tuple<std::uint64_t,ActorId,ProductId,TradeChannel>,QuoteId> quote_keys;
    SettlementHistory<TradeRecord> trades;
    std::uint64_t next_quote = 1, next_trade = 1;
    SettlementRecordPages<IntentId, PurchaseIntent> intents;
    std::map<std::tuple<std::uint64_t,ActorId,std::optional<ProductId>>,IntentId> intent_keys;
    SettlementRecordPages<OrderId, PurchaseOrder> orders;
    SettlementHistory<PurchaseOrderHistoryEntry> order_history;
    std::uint64_t next_intent=1,next_order=1;

    static std::optional<Quantity> unitValue(const PurchaseIntent& intent,ProductId product,const GoodsSetup& setup) {
        if(intent.target_product) return *intent.target_product==product?std::optional<Quantity>(Quantity(1)):std::nullopt;
        const auto found=setup.food_units.find(product);
        return found==setup.food_units.end()?std::nullopt:std::optional<Quantity>(found->second);
    }
    Quantity demand(ProductId product,std::uint64_t day) const {
        Quantity result(0);
        const auto first = intent_keys.lower_bound({day, ActorId(1), std::nullopt});
        for (auto row = first; row != intent_keys.end() && std::get<0>(row->first) == day; ++row) {
            const auto& intent = intents.at(row->second);
            const auto bought=intent.purchases.find(product);
            if(bought!=intent.purchases.end()) result=result.add(bought->second);
            if(intent.current_plan) {
                const auto& order=orders.at(*intent.current_plan);
                if(quotes.at(order.quote_id).product==product) result=result.add(order.planned_quantity);
            }
        }
        return result;
    }
    void recordOrder(const PurchaseOrderCommand& command,SettlementResult& result,
                     const ActorRegistry& registry,const GoodsSetup& setup) {
        const auto* found = intents.find(command.intent_id);
        if (!found || found->actor != command.actor_id) return;
        const auto& initial = *found;
        const auto quote=quotes.find(command.quote_id);
        if(next_order>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            throw std::overflow_error("order IDs exhausted");
        const auto id=OrderId(next_order++);
        const bool successful=result.status!=SettlementStatus::Rejected;
        const bool economic_rejection=result.reason==SettlementReason::InsufficientFunds ||
            result.reason==SettlementReason::InsufficientGoods || result.reason==SettlementReason::UsedTool;
        const bool plan=(successful || economic_rejection) && quote!=quotes.end() &&
            initial.day==command.time.day && initial.revision==command.intent_version &&
            unitValue(initial,quote->second.product,setup).has_value();
        Quantity planned(0);
        if(plan) {
            auto& intent = intents.edit(command.intent_id);
            if(intent.current_plan) {
                auto& previous = orders.edit(*intent.current_plan);
                previous.state=PurchaseOrderState::Replaced;previous.planned_quantity=Quantity(0);
                order_history.push_back({{command.command_id,command.time,intent.id,previous.id,
                    PurchaseOrderState::Replaced,intent.revision,previous.unfilled_quantity,Money(0)},SettlementReason::None});
            }
            if(successful) {
                const auto factor=*unitValue(intent,quote->second.product,setup);
                intent.fulfilled=intent.fulfilled.add(cappedFoodCredit(result.filled_quantity,factor,intent.remainingNeed()));
                intent.purchased_units=intent.purchased_units.add(result.filled_quantity);
                intent.spent=intent.spent.add(result.amount);
                const auto it=intent.purchases.find(quote->second.product);
                const auto before=it==intent.purchases.end()?Quantity(0):it->second;
                intent.purchases.insert_or_assign(quote->second.product,before.add(result.filled_quantity));
            }
            if(intent.revision==static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                throw std::overflow_error("intent revision exhausted");
            ++intent.revision;
            const auto remaining=command.quantity.subtract(result.filled_quantity);
            const auto affordable=std::min({command.max_payment.subtract(result.amount).value(),intent.remainingBudget().value(),
                balance(registry.accountFor(intent.actor).id).value()})/quote->second.unit_price.value();
            planned=Quantity(std::min({remaining.value(),intent.remainingUnits().value(),affordable,
                foodQuantityCeiling(intent.remainingNeed(),*unitValue(intent,quote->second.product,setup))}));
            intent.current_plan=planned.value()?std::optional<OrderId>(id):std::nullopt;
        }
        const auto& intent = intents.at(command.intent_id);
        const auto status=successful?(result.status==SettlementStatus::PartiallySucceeded
            ?PurchaseOrderState::PartiallyFilled:PurchaseOrderState::Filled):PurchaseOrderState::Rejected;
        orders.emplace(id,PurchaseOrder{id,intent.id,command.quote_id,command.quantity,result.filled_quantity,
            command.quantity.subtract(result.filled_quantity),planned,Quantity(0),result.amount,status});
        order_history.push_back({{command.command_id,command.time,intent.id,id,status,intent.revision,
            result.filled_quantity,result.amount},result.reason});
        result.intent_id=intent.id;result.order_id=id;result.intent_version=intent.revision;
        if (successful && !trades.empty()) {
            auto& trade = trades.mutableBack();
            trade.intent_id = intent.id;
            trade.order_id = id;
        }
        // Observation counters must also fit before the asset candidate is published.
        if(quote!=quotes.end()) demand(quote->second.product,command.time.day);
    }
    Quantity quantity(ActorId actor,ProductId product,const GoodsSetup& setup) const {
        if(setup.tool_products.count(product)) {
            std::int64_t count=0;for(const auto& row:tools)if(row.second.owner==actor && row.second.product==product &&
                row.second.state!=ToolState::Disposed)count=checkedAdd(count,1);
            return Quantity(count);
        }
        const auto found=goods.find({actor,product});return found==goods.end()?Quantity(0):found->second;
    }
    Money cost(ActorId actor,ProductId product,const GoodsSetup& setup) const {
        if(setup.tool_products.count(product)) {
            Money sum(0);for(const auto& row:tools)if(row.second.owner==actor && row.second.product==product && row.second.state!=ToolState::Disposed)
                sum=sum.add(row.second.book_value);
            return sum;
        }
        const auto found=inventory_cost.find({actor,product});return found==inventory_cost.end()?Money(0):found->second;
    }
    Money initial_total{0};
    std::uint64_t version = 0;
    std::optional<GameTime> last_time;

    Money balance(AccountId account) const {
        const auto it = cash.find(account);
        return it == cash.end() ? Money(0) : it->second;
    }

    Money total() const {
        Money sum(0);
        for (const auto& entry : cash) sum = sum.add(entry.second);
        return sum;
    }
};

namespace {

template<class Variant, std::size_t I = 0>
Variant decodeJournalCommand(journal_wire::Reader& reader, std::uint64_t tag) {
    if constexpr (I == std::variant_size_v<Variant>) {
        throw std::runtime_error("unsupported journal command type");
    } else {
        if (tag == I + 1) return reader.get<std::variant_alternative_t<I, Variant>>();
        return decodeJournalCommand<Variant, I + 1>(reader, tag);
    }
}

} // namespace

std::string SettlementService::journalRegistryMetadata() const {
    journal_wire::Writer wire;
    wire.integer(registry_.actorCount());
    for (std::uint64_t number = 1; number <= registry_.actorCount(); ++number) {
        const auto& actor = registry_.actor(ActorId(number));
        wire.fields(actor.id, actor.account_id, actor.key, actor.name, actor.kind,
                    actor.owner_person_id, actor.active, actor.personality.has_value());
        if (actor.personality) {
            for (auto trait : actor.personality->values()) wire.put(trait);
        }
        std::optional<StoreId> store;
        try { store = registry_.storeFor(actor.id); } catch (const std::out_of_range&) {}
        wire.put(store);
        if (store) wire.put(registry_.store(*store).active);
    }
    return wire.bytes();
}

std::string SettlementService::openingJournalPayload(const std::string& scenario) const {
    journal_wire::Writer wire;
    wire.fields(scenario, state_->opening_cash, goods_setup_, fiscal_setup_.tax_basis_points);
    wire.put(journalRegistryMetadata());
    if (!goods_setup_.primary_production.empty()) {
        wire.fields(std::string("primary-production.v1"), goods_setup_.primary_production);
    }
    if (!goods_setup_.processing_production.empty()) {
        wire.fields(std::string("processing-production.v1"), goods_setup_.processing_production);
    }
    if (!goods_setup_.merchant_units_per_labor.empty()) {
        wire.fields(std::string("merchant-handling.v1"), goods_setup_.merchant_units_per_labor);
    }
    if (goods_setup_.require_village_checkpoints) wire.put(std::string("village-checkpoints.v1"));
    if (!goods_setup_.configuration_fingerprint.empty()) {
        if (!validRequestHash(goods_setup_.configuration_fingerprint)) {
            throw std::invalid_argument("invalid configuration fingerprint");
        }
        wire.fields(std::string("configuration-fingerprint.v1"), goods_setup_.configuration_fingerprint);
    }
    const auto writeWindow = [&](const DatedQuantityLimit& window) {
        wire.fields(window.first_day, window.last_day, window.normal, window.during);
    };
    if (goods_setup_.food_need_window) {
        wire.put(std::string("food-need-window.v1"));
        writeWindow(*goods_setup_.food_need_window);
    }
    if (!goods_setup_.production_windows.empty()) {
        wire.fields(std::string("production-windows.v1"), goods_setup_.production_windows.size());
        for (const auto& [actor, window] : goods_setup_.production_windows) {
            wire.put(actor);
            writeWindow(window);
        }
    }
    return wire.bytes();
}

void SettlementService::startJournal(std::shared_ptr<SettlementJournal> journal, const std::string& scenario) {
    const ExecutionGuard guard(executing_);
    if (!journal || journal_ || replay_record_ || state_->version || !processed_->values.empty() ||
        !state_->quotes.empty() || journal_open_day_ || journal_last_day_) {
        throw std::logic_error("journal requires an untouched opening state");
    }
    auto metadata_version = registry_.metadataVersion();
    auto metadata = journalRegistryMetadata();
    journal->append(JournalKind::Opening, openingJournalPayload(scenario));
    journal_registry_.swap(metadata);
    journal_registry_version_ = std::move(metadata_version);
    journal_ = std::move(journal);
}

void SettlementService::appendJournal(JournalKind kind, const std::string& payload) {
    if (replay_record_) {
        if (replay_matched_ || replay_record_->kind != kind || replay_record_->payload != payload) {
            throw std::runtime_error("journal replay differs from saved result or asset delta");
        }
        replay_matched_ = true;
    } else if (journal_) {
        if (registry_.metadataVersion() != journal_registry_version_) {
            if (journalRegistryMetadata() != journal_registry_) {
                throw std::runtime_error("actor registry changed during a journaled run");
            }
            // A separately constructed registry can carry identical opening metadata.
            journal_registry_version_ = registry_.metadataVersion();
        }
        journal_->append(kind, payload);
    } else {
        throw std::logic_error("journal is not enabled");
    }
}

void SettlementService::requireJournalDay(std::uint64_t day) const {
    if ((journal_ || replay_record_) && (!journal_open_day_ || *journal_open_day_ != day)) {
        throw std::runtime_error("journal event does not belong to the open day");
    }
}

void SettlementService::journalDayStarted(std::uint64_t day) {
    if (!journal_ && !replay_record_) throw std::logic_error("journal is not enabled");
    beginDay(day);
}

void SettlementService::beginDay(std::uint64_t day) {
    const ExecutionGuard guard(executing_);
    constexpr auto max_day = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (journal_open_day_ || day > max_day || day != journal_last_day_ + 1) {
        throw std::runtime_error("days must start in sequence");
    }
    journal_wire::Writer wire;
    wire.fields(day, state_->version);
    if (journal_ || replay_record_) appendJournal(JournalKind::DayStarted, wire.bytes());
    journal_open_day_ = day;
}

void SettlementService::journalDayCommitted(std::uint64_t day, CommittedDayData data) {
    if (!journal_ && !replay_record_) throw std::logic_error("journal is not enabled");
    commitDay(day, std::move(data));
}

void SettlementService::commitDay(std::uint64_t day, CommittedDayData data) {
    const ExecutionGuard guard(executing_);
    if (journal_open_day_ != day || !pending_decisions_.empty() || !auditConservation() || !state_->last_time ||
        state_->last_time->day != day || state_->last_time->phase != 12 ||
        state_->labor_day != day || !state_->labor_closed) {
        throw std::runtime_error("cannot commit day before settlement and day-end checks");
    }
    for (const auto& [product, price] : data.reference_prices) {
        if (!goods_setup_.products.count(product) || price.value() == 0) {
            throw std::invalid_argument("invalid closing reference price");
        }
    }
    for (const auto& entry : data.next_labor_capacity) {
        if (registry_.actor(entry.first).kind != ActorKind::Person) {
            throw std::invalid_argument("closing labor capacity needs a person");
        }
    }
    for (const auto& [person, satisfaction] : data.satisfaction) {
        if (registry_.actor(person).kind != ActorKind::Person || satisfaction < 0 || satisfaction > 100) {
            throw std::invalid_argument("invalid closing satisfaction");
        }
    }
    const auto configured_need = scheduledFoodNeed(day);
    if (configured_need && data.life.size() != registry_.population()) {
        throw std::invalid_argument("scheduled food need requires the complete population");
    }
    if (!data.life.empty()) {
        std::map<ActorId, Quantity> consumed;
        for (auto row = state_->goods_history.rbegin(); row != state_->goods_history.rend() && row->time.day == day; ++row) {
            if (row->kind != GoodsEntryKind::Consumption || !data.life.count(row->actor_id)) continue;
            const auto conversion = foodUnitValue(row->product_id);
            if (!conversion) continue;
            const auto value = consumed.try_emplace(row->actor_id, Quantity(0)).first;
            value->second = value->second.add(row->quantity.multiply(conversion->value()));
        }
        for (const auto& [actor, record] : data.life) {
            const auto amount = consumed.try_emplace(actor, Quantity(0)).first->second;
            const auto capacity = laborCapacity(actor, day);
            const auto next = data.next_labor_capacity.find(actor);
            if (!capacity || !(*capacity == record.capacity_today) ||
                next == data.next_labor_capacity.end() || !(next->second == record.next_capacity) ||
                !record.need.value() || (configured_need && !(*configured_need == record.need)) || !(record.consumed == amount) ||
                record.fulfilled.value() != std::min(record.need.value(), amount.value()) ||
                !(record.need.subtract(record.fulfilled) == record.shortage) ||
                record.shortage_days < 0 || record.fasting_days < 0 || record.fasting_days > record.shortage_days ||
                (record.shortage_days > 0) != (record.shortage.value() > 0) ||
                (record.fasting_days > 0) != (record.fulfilled.value() == 0)) {
                throw std::invalid_argument("life record does not match the closed settlement day");
            }
            const circulation::Life rules{record.need.value(), record.labor_base.value(), record.labor_min.value()};
            if (!(circulation::laborFromFulfillment(rules, record.fulfilled) == record.next_capacity)) {
                throw std::invalid_argument("life record has an incorrect next labor capacity");
            }
            if (journal_last_data_) {
                const auto prior = journal_last_data_->life.find(actor);
                if (prior != journal_last_data_->life.end()) {
                    const auto shortage = record.shortage.value() ? checkedAdd(prior->second.shortage_days, 1) : 0;
                    const auto fasting = record.fulfilled.value() ? 0 : checkedAdd(prior->second.fasting_days, 1);
                    if (shortage != record.shortage_days || fasting != record.fasting_days ||
                        !(prior->second.next_capacity == record.capacity_today) ||
                        (!configured_need && !(prior->second.need == record.need)) ||
                        !(prior->second.labor_base == record.labor_base) || !(prior->second.labor_min == record.labor_min)) {
                        throw std::invalid_argument("life record does not continue the previous committed day");
                    }
                }
            }
        }
    }
    if (data.economy) {
        const auto& economy = *data.economy;
        if (data.life.empty() || data.life.size() != economy.shortfalls.size() ||
            economy.below_half_streak < 0 || economy.village_impaired != (economy.below_half_streak >= 14)) {
            throw std::invalid_argument("economic record requires a valid daily life summary");
        }
        Quantity need(0), covered(0);
        for (const auto& [actor, portions] : economy.shortfalls) {
            Quantity quantity(0);
            for (const auto& [reason, amount] : portions) {
                if (reason < FoodShortfallReason::ConsumptionChoice || reason > FoodShortfallReason::StockShortage ||
                    !amount.value()) throw std::invalid_argument("invalid committed food shortfall cause");
                quantity = quantity.add(amount);
            }
            const auto& life = data.life.at(actor);
            if (!(quantity == life.shortage)) throw std::invalid_argument("food shortfall causes do not reconcile");
            need = need.add(life.need);
            covered = covered.add(life.fulfilled);
        }
        const auto below_half = covered.value() < need.value() - need.value() / 2;
        if (below_half != (economy.below_half_streak > 0)) throw std::invalid_argument("invalid village impairment streak");
        const auto prior = lastCommittedEconomy();
        if (prior) {
            const auto& previous = *prior;
            if (previous.operations.size() != economy.operations.size() ||
                economy.below_half_streak != (below_half ? checkedAdd(previous.below_half_streak, 1) : 0) ||
                (previous.village_impaired != economy.village_impaired) != economy.changed_impairment.has_value()) {
                throw std::invalid_argument("village impairment does not continue from the previous day");
            }
        }
        if (!prior && (economy.below_half_streak != (below_half ? 1 : 0) || economy.changed_impairment)) {
            throw std::invalid_argument("nonzero initial village impairment history");
        }
        if (economy.changed_impairment && *economy.changed_impairment != economy.village_impaired) {
            throw std::invalid_argument("village impairment transition does not match daily condition");
        }
        for (const auto& [actor, business] : economy.operations) {
            if (registry_.actor(actor).kind != ActorKind::Business || business.active != (business.activity.value() > 0) ||
                business.reason < OperatingReason::Plan || business.reason > OperatingReason::Stock ||
                (business.active && business.reason != OperatingReason::Plan) ||
                business.days_in_state <= 0 || business.days_for_reason <= 0 ||
                business.days_for_reason > business.days_in_state ||
                (business.resumed && (*business.resumed != business.active || business.days_in_state != 1))) {
                throw std::invalid_argument("invalid committed business operation");
            }
            const auto previous = prior ? &prior->operations.at(actor) : nullptr;
            const bool was_active = previous ? previous->active : true;
            const auto in_state = was_active == business.active && previous ? checkedAdd(previous->days_in_state, 1) : 1;
            const auto for_reason = was_active == business.active && previous && business.reason == previous->reason
                ? checkedAdd(previous->days_for_reason, 1) : 1;
            if (business.days_in_state != in_state || business.days_for_reason != for_reason ||
                (was_active != business.active) != business.resumed.has_value()) {
                throw std::invalid_argument("business operation does not continue from the previous day");
            }
        }
    }
    if (goods_setup_.require_village_checkpoints && !data.village) {
        throw std::invalid_argument("configured village requires a complete next-day checkpoint");
    }
    if (data.village) {
        const auto& village = *data.village;
        if (!data.economy || village.effective_day != day + 1 ||
            village.effective_day > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            throw std::invalid_argument("invalid next-day village date");
        }
        std::set<std::tuple<ActorId, ProductId, TradeChannel>> keys;
        for (const auto& row : village.prices) {
            if (!row.price.value() || !findQuote(row.seller, row.product, day, row.channel) ||
                !keys.emplace(row.seller, row.product, row.channel).second) {
                throw std::invalid_argument("next-day price needs a unique today listing");
            }
        }
        if (keys.size() != publicQuotes(day).size()) throw std::invalid_argument("incomplete next-day quote book");
        if (village.plans.size() != goods_setup_.primary_production.size() + goods_setup_.processing_production.size()) {
            throw std::invalid_argument("incomplete next-day operating plan set");
        }
        for (const auto& [actor, plan] : village.plans) {
            const auto& business = registry_.actor(actor);
            const auto* rule = hasPrimaryProduction(actor) ? &primaryProductionRule(actor) :
                hasProcessingProduction(actor) ? &processingProductionRule(actor) : nullptr;
            if (!business.active || business.kind != ActorKind::Business || !rule || plan.recipe != rule->recipe ||
                plan.version != village.effective_day || plan.target_batches.value() >
                    availableProductionCapacity(actor, village.effective_day, *rule).value() ||
                plan.planned_batches.value() > plan.target_batches.value() ||
                plan.wages.add(plan.materials).add(plan.tools).add(plan.purchases).add(plan.reserve).value() >
                    balance(business.account_id).value()) {
                throw std::invalid_argument("invalid next-day business plan");
            }
        }
        if (village.shops.size() != goods_setup_.merchant_units_per_labor.size()) {
            throw std::invalid_argument("incomplete next-day merchant plan set");
        }
        for (const auto& [actor, shop] : village.shops) {
            if (!goods_setup_.merchant_units_per_labor.count(actor) ||
                !keys.count({actor, shop.product, TradeChannel::Retail}) ||
                shop.wage_budget.add(shop.stock_budget).add(shop.reserve).value() >
                    balance(registry_.accountFor(actor).id).value()) {
                throw std::invalid_argument("invalid next-day merchant plan");
            }
        }
    }
    journal_wire::Writer wire;
    wire.fields(day, state_->version, state_->initial_total, data);
    if (!data.life.empty()) wire.fields(std::string("life-day.v1"), data.life);
    if (data.economy) wire.fields(std::string("economy-day.v1"), *data.economy);
    if (data.village) wire.fields(std::string("village-day.v1"), *data.village);
    if (journal_ || replay_record_) appendJournal(JournalKind::DayCommitted, wire.bytes());
    journal_open_day_.reset();
    journal_last_day_ = day;
    static_assert(std::is_nothrow_move_constructible_v<CommittedDayData>);
    journal_last_data_.emplace(std::move(data));
}

std::vector<DecisionTrace> SettlementService::decisionTraces(bool committed_only) const {
    std::vector<DecisionTrace> traces;
    for (const auto& trace : decision_traces_) {
        if (!committed_only || trace.time.day <= lastCommittedDay()) traces.push_back(trace);
    }
    return traces;
}

std::vector<DecisionTrace> SettlementService::committedDecisionDay(std::uint64_t day) const {
    if (!day || day > lastCommittedDay()) return {};
    const auto begin = std::lower_bound(decision_traces_.begin(), decision_traces_.end(), day,
        [](const DecisionTrace& trace, std::uint64_t value) { return trace.time.day < value; });
    const auto end = std::upper_bound(begin, decision_traces_.end(), day,
        [](std::uint64_t value, const DecisionTrace& trace) { return value < trace.time.day; });
    return {begin, end};
}

void SettlementService::recordDecisionTrace(DecisionTrace trace) {
    const ExecutionGuard guard(executing_);
    const auto& actor = registry_.actor(trace.actor);
    if (journal_open_day_ != trace.time.day || trace.time.phase <= 1 || trace.time.phase == 10 ||
        !trace.time.sequence_in_day || !validDecisionId(trace.run_id) || !validDecisionId(trace.decision_id) ||
        !actor.active || (actor.kind != ActorKind::Person && actor.kind != ActorKind::Business) ||
        (trace.kind != DecisionTraceKind::Result &&
         (!pending_decisions_.empty() || (!decision_traces_.empty() && !follows(trace.time, decision_traces_.back().time)) ||
          (state_->last_time && !follows(trace.time, *state_->last_time))))) {
        throw std::invalid_argument("invalid or unordered decision trace");
    }
    auto pending = pending_decisions_;
    switch (trace.kind) {
        case DecisionTraceKind::Choice:
            if (trace.command || !validDecisionId(trace.candidate_id) || !validRequestHash(trace.input_hash) ||
                std::none_of(decision_reason_names.begin(), decision_reason_names.end(),
                    [&](const char* reason) { return trace.reason == reason; }) || trace.outcome != "SELECTED" ||
                !pending.emplace(trace.decision_id, trace).second) {
                throw std::invalid_argument("invalid or duplicate selected decision");
            }
            break;
        case DecisionTraceKind::Result: {
            const auto choice = pending.find(trace.decision_id);
            if (choice == pending.end() || !(choice->second.time == trace.time) || choice->second.actor != trace.actor ||
                choice->second.run_id != trace.run_id || choice->second.input_hash != trace.input_hash ||
                choice->second.candidate_id != trace.candidate_id || choice->second.reason != trace.reason) {
                throw std::invalid_argument("result does not identify its selected decision");
            }
            if (trace.command) {
                const auto command = processed_->values.find(*trace.command);
                if (command == processed_->values.end()) throw std::invalid_argument("decision result references an unknown command");
                const auto tied = std::visit([&](const auto& row) {
                    const auto deciding_actor = [&] {
                        if constexpr (std::is_same_v<std::decay_t<decltype(row)>, LoanOriginationCommand>) {
                            return row.borrower;
                        } else if constexpr (std::is_same_v<std::decay_t<decltype(row)>, EmploymentCommand>) {
                            return row.worker;
                        } else {
                            return row.actor_id;
                        }
                    }();
                    return deciding_actor == trace.actor && row.request_hash == trace.input_hash && row.time == trace.time;
                }, command->second.command);
                const auto status = command->second.result.status;
                const auto expected = status == SettlementStatus::Succeeded ? "APPLIED" :
                    status == SettlementStatus::PartiallySucceeded ? "PARTIAL" : "REJECTED";
                if (!tied || trace.outcome != expected) throw std::invalid_argument("decision result does not match settlement");
            } else if (trace.outcome != "PASSED" && trace.outcome != "PREPARED" && trace.outcome != "STALE") {
                throw std::invalid_argument("decision result without a command");
            }
            pending.erase(choice);
            break;
        }
        case DecisionTraceKind::SearchEnd:
            if (trace.command || !trace.input_hash.empty() || !trace.candidate_id.empty() || trace.outcome != trace.reason ||
                (trace.outcome != "SEARCH_LIMIT" && trace.outcome != "FILLED" && trace.outcome != "BUDGET_EXHAUSTED" &&
                 trace.outcome != "OFFERS_EXHAUSTED" && trace.outcome != "POLICY_PASS" && trace.outcome != "STALE_STATE" && trace.outcome != "UNIT_LIMIT")) {
                throw std::invalid_argument("invalid end of decision search");
            }
            break;
        default:
            throw std::invalid_argument("unknown decision trace type");
    }
    journal_wire::Writer wire;
    if (journal_ || replay_record_) wire.put(trace);
    decision_traces_.push_back(std::move(trace));
    try {
        if (journal_ || replay_record_) appendJournal(JournalKind::Decision, wire.bytes());
    } catch (...) {
        decision_traces_.pop_back();
        throw;
    }
    pending_decisions_.swap(pending);
}

void SettlementService::beforeStatePublish() {
    if (journal_) journal_->publicationBoundary(JournalStage::BeforeStatePublish);
}
void SettlementService::afterStatePublish() {
    if (journal_) journal_->publicationBoundary(JournalStage::AfterStatePublish);
}

void SettlementService::publishJournalCommand(const State& next, const ProcessedCommands& prepared, CommandId id) {
    using namespace journal_wire;
    const auto& paired = prepared.values.at(id);
    Writer wire;
    wire.integer(paired.command.index() + 1);
    std::visit([&](const auto& command) {
        requireJournalDay(command.time.day);
        wire.put(command);
    }, paired.command);
    wire.put(paired.result);
    mapDelta(wire, state_->cash, next.cash);
    mapDelta(wire, state_->goods, next.goods);
    mapDelta(wire, state_->tools, next.tools);
    mapDelta(wire, state_->loans, next.loans);
    mapDelta(wire, state_->labor_slots, next.labor_slots);
    mapDelta(wire, state_->capacities, next.capacities);
    mapDelta(wire, state_->inventory_cost, next.inventory_cost);
    mapDelta(wire, state_->tool_wear_bases, next.tool_wear_bases);
    mapDelta(wire, state_->accounting_totals, next.accounting_totals);
    mapDelta(wire, state_->income_tax, next.income_tax);
    mapDelta(wire, state_->government_budgets, next.government_budgets);
    mapDelta(wire, state_->government_opening_cash, next.government_opening_cash);
    mapDelta(wire, state_->additional_capital, next.additional_capital);
    mapDelta(wire, state_->working_reserves, next.working_reserves);
    mapDelta(wire, state_->finance_days, next.finance_days);
    mapDelta(wire, state_->intents, next.intents);
    mapDelta(wire, state_->orders, next.orders);
    std::vector<std::pair<std::uint64_t, ActorId>> distributions;
    std::set_difference(next.distributed_days.begin(), next.distributed_days.end(),
                        state_->distributed_days.begin(), state_->distributed_days.end(),
                        std::back_inserter(distributions));
    wire.put(distributions);
    wire.fields(next.last_time, next.labor_day, next.labor_initialized, next.labor_closed,
                next.next_tool, next.next_loan, next.next_quote, next.next_trade, next.next_intent, next.next_order);
    appended(wire, state_->trades, next.trades);
    appended(wire, state_->goods_history, next.goods_history);
    appended(wire, state_->tool_history, next.tool_history);
    appended(wire, state_->loan_history, next.loan_history);
    appended(wire, state_->labor_history, next.labor_history);
    appended(wire, state_->income_history, next.income_history);
    appended(wire, state_->spending_history, next.spending_history);
    appended(wire, state_->order_history, next.order_history);
    appended(wire, state_->accounting_history, next.accounting_history);
    appended(wire, state_->cost_history, next.cost_history);
    appended(wire, state_->capital_history, next.capital_history);
    if (!goods_setup_.merchant_units_per_labor.empty()) {
        mapDelta(wire, state_->handling, next.handling);
    }
    appendJournal(JournalKind::Command, wire.bytes());
}

JournalRecovery SettlementService::recoverJournal(JournalReader& reader, const std::string& scenario) {
    if (executing_ || journal_ || replay_record_ || state_->version || !processed_->values.empty() ||
        !state_->quotes.empty() || journal_open_day_ || journal_last_day_) {
        throw std::logic_error("journal recovery requires an untouched opening state");
    }
    const auto opening = reader.next();
    if (!opening || opening->kind != JournalKind::Opening || opening->payload != openingJournalPayload(scenario)) {
        throw std::runtime_error("journal opening configuration does not match");
    }
    auto original = std::make_unique<State>(*state_);
    std::uint64_t records = 1;
    try {
        while (const auto row = reader.next()) {
            replay_record_ = &*row;
            replay_matched_ = false;
            journal_wire::Reader wire(row->payload);
            switch (row->kind) {
                case JournalKind::Opening:
                    throw std::runtime_error("duplicate journal opening");
                case JournalKind::DayStarted:
                    journalDayStarted(wire.get<std::uint64_t>());
                    break;
                case JournalKind::DayCommitted: {
                    const auto day = wire.get<std::uint64_t>();
                    wire.get<std::uint64_t>(); // state version, compared when generating the same record
                    wire.get<Money>();         // opening cash total
                    auto data = wire.get<CommittedDayData>();
                    if (!wire.empty()) {
                        if (wire.get<std::string>() != "life-day.v1") throw std::runtime_error("unknown committed day extension");
                        data.life = wire.get<std::map<ActorId, CommittedLifeData>>();
                    }
                    if (!wire.empty()) {
                        if (wire.get<std::string>() != "economy-day.v1") throw std::runtime_error("unknown economic day extension");
                        data.economy = wire.get<CommittedEconomyData>();
                    }
                    if (!wire.empty()) {
                        if (wire.get<std::string>() != "village-day.v1") throw std::runtime_error("unknown village day extension");
                        data.village = wire.get<CommittedVillageData>();
                    }
                    wire.end();
                    journalDayCommitted(day, std::move(data));
                    break;
                }
                case JournalKind::Quote: {
                    const auto quote = wire.get<Quote>();
                    wire.end();
                    publishQuote(quote.seller, quote.product, quote.unit_price, quote.day, quote.price_version,
                                 quote.channel, quote.store);
                    break;
                }
                case JournalKind::Decision: {
                    auto trace = wire.get<DecisionTrace>();
                    wire.end();
                    recordDecisionTrace(std::move(trace));
                    break;
                }
                case JournalKind::Command: {
                    const auto tag = wire.get<std::uint64_t>();
                    const auto command = decodeJournalCommand<ProcessedCommands::Command>(wire, tag);
                    std::visit([&](const auto& request) { execute(request); }, command);
                    break;
                }
            }
            if (!replay_matched_) throw std::runtime_error("journal record did not publish a result");
            ++records;
            replay_record_ = nullptr;
        }
        if (!auditConservation()) throw std::runtime_error("replayed assets violate conservation");
        return {journal_last_day_, journal_open_day_, reader.partialTail(), records, journal_last_data_};
    } catch (...) {
        replay_record_ = nullptr;
        replay_matched_ = false;
        state_.swap(original);
        processed_->values.clear();
        journal_open_day_.reset();
        journal_last_day_ = 0;
        journal_last_data_.reset();
        pending_decisions_.clear();
        decision_traces_.clear();
        throw;
    }
}

bool SettlementService::auditConservation() const {
    if (!(state_->total() == state_->initial_total)) return false;
    std::map<std::pair<ActorId, ProductId>, std::int64_t> expected;
    for (const auto& [key, quantity] : goods_setup_.balances) expected.emplace(key, quantity.value());
    for (const auto& tool : goods_setup_.tools) {
        if (tool.state != ToolState::Disposed) {
            auto& count = expected[{tool.owner, tool.product}];
            count = checkedAdd(count, 1);
        }
    }
    for (const auto& entry : state_->goods_history) {
        auto& amount = expected[{entry.actor_id, entry.product_id}];
        switch (entry.kind) {
            case GoodsEntryKind::Production:
            case GoodsEntryKind::Receipt:
                if (entry.quantity.value() > std::numeric_limits<std::int64_t>::max() - amount) return false;
                amount += entry.quantity.value();
                break;
            case GoodsEntryKind::Delivery:
            case GoodsEntryKind::Input:
            case GoodsEntryKind::Consumption:
            case GoodsEntryKind::Disposal:
                if (entry.quantity.value() > amount) return false;
                amount -= entry.quantity.value();
                break;
            default:
                return false;
        }
    }
    for (const auto& [key, amount] : expected) {
        if (state_->quantity(key.first, key.second, goods_setup_).value() != amount) return false;
    }
    for (const auto& [key, amount] : state_->goods) {
        if (amount.value() && !expected.count(key)) return false;
    }
    for (const auto& [id, tool] : state_->tools) {
        (void)id;
        if (tool.state != ToolState::Disposed && !expected.count({tool.owner, tool.product})) return false;
    }
    if (!goods_setup_.merchant_units_per_labor.empty()) {
        std::map<std::pair<std::uint64_t, ActorId>, Quantity> units, labor;
        const auto add = [](auto& rows, std::uint64_t day, ActorId actor, Quantity quantity) {
            const auto at = rows.try_emplace(std::make_pair(day, actor), Quantity(0)).first;
            at->second = at->second.add(quantity);
        };
        for (const auto& trade : state_->trades) {
            for (auto actor : {trade.buyer, trade.seller}) {
                if (goods_setup_.merchant_units_per_labor.count(actor)) add(units, trade.time.day, actor, trade.quantity);
            }
        }
        for (const auto& entry : state_->labor_history) {
            if (entry.kind == LaborEntryKind::Consumed && goods_setup_.merchant_units_per_labor.count(entry.employer)) {
                add(labor, entry.time.day, entry.employer, entry.units);
            }
        }
        if (units != state_->handling || units.size() != labor.size()) return false;
        for (const auto& [key, number] : units) {
            const auto used = labor.find(key);
            if (used == labor.end() || used->second.value() !=
                foodQuantityCeiling(number, goods_setup_.merchant_units_per_labor.at(key.second))) return false;
        }
    }
    return true;
}

void SettlementService::applyAccounting(State& next,CommandId command_id,const GameTime& time) {
    std::map<ActorId,std::vector<std::int64_t>> profit_changes,cash_changes;
    const auto profitActor=[&](ActorId actor) {
        const auto kind=registry_.actor(actor).kind;return kind==ActorKind::Business || kind==ActorKind::Lender;
    };
    const auto post=[&](ActorId actor,AccountingKind kind,Money amount,std::int64_t delta=0) {
        auto& totals=next.accounting_totals[actor];
        Money* field=nullptr;
        switch(kind) {
        case AccountingKind::Sale:field=&totals.sales;break;
        case AccountingKind::CostOfSales:field=&totals.cost_of_sales;break;
        case AccountingKind::Wage:field=&totals.wages;break;
        case AccountingKind::Wear:field=&totals.wear;break;
        case AccountingKind::InventoryLoss:field=&totals.inventory_loss;break;
        case AccountingKind::InterestExpense:field=&totals.interest_expense;break;
        case AccountingKind::InterestIncome:field=&totals.interest_income;break;
        case AccountingKind::BusinessSubsidy:field=&totals.subsidies;break;
        case AccountingKind::ForgivenPrincipal:field=&totals.forgiven_principal;break;
        case AccountingKind::ForgivenInterest:field=&totals.forgiven_interest;break;
        case AccountingKind::BadDebtPrincipal:field=&totals.bad_debt_principal;break;
        case AccountingKind::BadDebtInterest:field=&totals.bad_debt_interest;break;
        case AccountingKind::Distribution:field=&totals.distributions;break;
        case AccountingKind::OperatingCash:break;
        }
        if(field)*field=field->add(amount);
        if(!profitActor(actor))delta=0;
        profit_changes[actor].push_back(delta);
        next.accounting_history.push_back({command_id,time,actor,kind,amount,delta,0});
    };
    const auto cash=[&](ActorId actor,std::int64_t amount) {cash_changes[actor].push_back(amount);};
    const auto costEntry=[&](ActorId actor,ProductId product,CostEntryKind kind,Quantity quantity,Money cost,
                             std::optional<ToolId> tool=std::nullopt) {
        next.cost_history.push_back({command_id,time,actor,product,kind,quantity,cost,tool});
    };
    const auto take=[&](ActorId actor,ProductId product,Quantity quantity) {
        const auto key=std::make_pair(actor,product);
        const auto cost=next.cost(actor,product,goods_setup_);
        const auto owned=state_->quantity(actor,product,goods_setup_);
        const auto removed=proportionalCost(cost,quantity,owned);
        next.inventory_cost.insert_or_assign(key,cost.subtract(removed));
        return removed;
    };
    const auto add=[&](ActorId actor,ProductId product,Money cost) {
        const auto key=std::make_pair(actor,product);
        next.inventory_cost.insert_or_assign(key,next.cost(actor,product,goods_setup_).add(cost));
    };
    const bool traded=next.trades.size()!=state_->trades.size();
    if(traded) {
        const auto& trade=next.trades.back();Money cost(0);
        if(goods_setup_.tool_products.count(trade.product)) {
            for(const auto id:trade.tool_ids)cost=cost.add(state_->tools.at(id).book_value);
        } else {
            cost=take(trade.seller,trade.product,trade.quantity);
            add(trade.buyer,trade.product,trade.amount);
        }
        costEntry(trade.seller,trade.product,CostEntryKind::Sale,trade.quantity,cost);
        costEntry(trade.buyer,trade.product,CostEntryKind::Purchase,trade.quantity,trade.amount);
        // A sale is one compound profit delta; its separate cost metric has no
        // second profit delta. This permits a maximum-value zero-margin sale.
        post(trade.seller,AccountingKind::Sale,trade.amount,trade.amount.value()-cost.value());
        post(trade.seller,AccountingKind::CostOfSales,cost);
        cash(trade.seller,trade.amount.value());cash(trade.buyer,-trade.amount.value());
    } else {
        std::vector<const GoodsEntry*> inputs,outputs;
        for(auto i=state_->goods_history.size();i<next.goods_history.size();++i) {
            const auto& entry=next.goods_history[i];
            if(entry.kind==GoodsEntryKind::Input)inputs.push_back(&entry);
            if(entry.kind==GoodsEntryKind::Production)outputs.push_back(&entry);
        }
        if(!inputs.empty()) {
            Money material(0);Quantity total_units(0);
            for(const auto* input:inputs) {
                const auto cost=take(input->actor_id,input->product_id,input->quantity);material=material.add(cost);
                costEntry(input->actor_id,input->product_id,CostEntryKind::MaterialInput,input->quantity,cost);
            }
            for(const auto* output:outputs)total_units=total_units.add(output->quantity);
            auto remaining_cost=material;auto remaining_units=total_units;
            for(const auto* output:outputs) {
                const auto share=proportionalCost(remaining_cost,output->quantity,remaining_units);
                remaining_cost=remaining_cost.subtract(share);remaining_units=remaining_units.subtract(output->quantity);
                if(goods_setup_.tool_products.count(output->product_id)) {
                    std::vector<ToolId> created;
                    for(auto i=state_->tool_history.size();i<next.tool_history.size();++i) {
                        const auto& event=next.tool_history[i];const auto& tool=next.tools.at(event.tool_id);
                        if(event.kind==ToolEntryKind::Created && tool.owner==output->actor_id && tool.product==output->product_id)created.push_back(tool.id);
                    }
                    if(created.size()!=static_cast<std::uint64_t>(output->quantity.value()))throw std::logic_error("tool output cost count mismatch");
                    for(std::size_t i=0;i<created.size();++i)next.tools.at(created[i]).book_value=Money(share.value()/output->quantity.value()+
                        (static_cast<std::int64_t>(i)<share.value()%output->quantity.value()?1:0));
                } else add(output->actor_id,output->product_id,share);
                costEntry(output->actor_id,output->product_id,CostEntryKind::Production,output->quantity,share);
            }
        } else {
            for(auto i=state_->goods_history.size();i<next.goods_history.size();++i) {
                const auto& entry=next.goods_history[i];
                if(entry.kind==GoodsEntryKind::Production) {
                    costEntry(entry.actor_id,entry.product_id,CostEntryKind::Production,entry.quantity,Money(0));
                } else if(entry.kind==GoodsEntryKind::Delivery) {
                    Money transferred(0);
                    if(goods_setup_.tool_products.count(entry.product_id)) {
                        for(auto j=state_->tool_history.size();j<next.tool_history.size();++j) {
                            const auto& event=next.tool_history[j];
                            if(event.kind==ToolEntryKind::Transferred && event.owner_before==entry.actor_id)
                                transferred=transferred.add(state_->tools.at(event.tool_id).book_value);
                        }
                    } else transferred=take(entry.actor_id,entry.product_id,entry.quantity);
                    const auto recipient=std::find_if(next.goods_history.beginFrom(state_->goods_history.size()),
                        next.goods_history.end(),[&](const auto& e){return e.kind==GoodsEntryKind::Receipt && e.product_id==entry.product_id;});
                    if(recipient==next.goods_history.end())throw std::logic_error("cost transfer missing receipt");
                    if(!goods_setup_.tool_products.count(entry.product_id))add(recipient->actor_id,entry.product_id,transferred);
                    costEntry(entry.actor_id,entry.product_id,CostEntryKind::TransferOut,entry.quantity,transferred);
                    costEntry(recipient->actor_id,entry.product_id,CostEntryKind::TransferIn,entry.quantity,transferred);
                } else if((entry.kind==GoodsEntryKind::Consumption || entry.kind==GoodsEntryKind::Disposal) &&
                          !goods_setup_.tool_products.count(entry.product_id)) {
                    const auto cost=take(entry.actor_id,entry.product_id,entry.quantity);
                    costEntry(entry.actor_id,entry.product_id,entry.kind==GoodsEntryKind::Disposal?CostEntryKind::Disposal:CostEntryKind::Consumption,
                        entry.quantity,cost);
                    post(entry.actor_id,AccountingKind::InventoryLoss,cost,-cost.value());
                }
            }
        }
    }
    for(auto i=state_->tool_history.size();i<next.tool_history.size();++i) {
        const auto& event=next.tool_history[i];auto& tool=next.tools.at(event.tool_id);
        if(event.kind==ToolEntryKind::Created || event.kind==ToolEntryKind::Transferred) {
            next.tool_wear_bases.insert_or_assign(tool.id,ToolWearBasis{tool.book_value,Money(0)});
        } else if(event.kind==ToolEntryKind::Worn) {
            auto& basis=next.tool_wear_bases.at(tool.id);
            const auto used=tool.initial_durability.subtract(tool.remaining_durability);
            const auto charged=proportionalCost(basis.original_cost,used,tool.initial_durability);
            const auto expense=charged.subtract(basis.charged);basis.charged=charged;
            tool.book_value=basis.original_cost.subtract(charged);
            post(tool.owner,AccountingKind::Wear,expense,-expense.value());
            costEntry(tool.owner,tool.product,CostEntryKind::Wear,
                event.durability_before.subtract(event.durability_after),expense,tool.id);
        }
    }
    for(auto i=state_->income_history.size();i<next.income_history.size();++i) {
        const auto& income=next.income_history[i];
        if(income.kind==IncomeKind::Wage) {
            post(income.payer,AccountingKind::Wage,income.gross,-income.gross.value());
            cash(income.payer,-income.gross.value());cash(income.recipient,income.net.value());
            cash(registry_.institution(ActorKind::Government),income.tax.value());
        } else post(income.payer,AccountingKind::Distribution,income.gross);
    }
    for(auto i=state_->spending_history.size();i<next.spending_history.size();++i) {
        const auto& entry=next.spending_history[i];
        if(entry.kind==SpendingKind::PublicWage)continue; // salary already counted once
        cash(registry_.institution(ActorKind::Government),-entry.paid.value());cash(entry.recipient,entry.paid.value());
        if(entry.kind==SpendingKind::BusinessSubsidy)post(entry.recipient,AccountingKind::BusinessSubsidy,entry.paid,entry.paid.value());
    }
    for(auto i=state_->loan_history.size();i<next.loan_history.size();++i) {
        const auto& entry=next.loan_history[i];const auto& loan=next.loans.at(entry.loan_id);
        if(entry.kind==LoanEntryKind::InterestAccrued) {
            post(loan.borrower,AccountingKind::InterestExpense,entry.interest_delta,-entry.interest_delta.value());
            post(loan.lender,AccountingKind::InterestIncome,entry.interest_delta,entry.interest_delta.value());
        } else if(entry.kind==LoanEntryKind::InterestRepaid) {
            cash(loan.borrower,-entry.interest_delta.value());cash(loan.lender,entry.interest_delta.value());
        } else if(entry.kind==LoanEntryKind::WrittenOff) {
            post(loan.borrower,AccountingKind::ForgivenPrincipal,entry.principal);
            post(loan.borrower,AccountingKind::ForgivenInterest,entry.interest_delta);
            post(loan.lender,AccountingKind::BadDebtPrincipal,entry.principal,-entry.principal.value());
            post(loan.lender,AccountingKind::BadDebtInterest,entry.interest_delta,-entry.interest_delta.value());
        }
    }
    for(const auto& row:profit_changes) {
        auto terms=row.second;terms.push_back(next.accounting_totals[row.first].profit);
        next.accounting_totals[row.first].profit=exactSignedSum(terms);
    }
    for(const auto& row:cash_changes) {
        const auto delta=exactSignedSum(row.second);auto& total=next.accounting_totals[row.first];
        total.operating_cash_flow=exactSignedSum({total.operating_cash_flow,delta});
        next.accounting_history.push_back({command_id,time,row.first,AccountingKind::OperatingCash,
            Money(delta<0?-delta:delta),0,delta});
    }
    std::map<std::pair<ActorId,ProductId>,Money> tool_totals;
    for(const auto& row:next.tools)if(row.second.state!=ToolState::Disposed) {
        const auto key=std::make_pair(row.second.owner,row.second.product);
        const auto found=tool_totals.find(key);const auto prior=found==tool_totals.end()?Money(0):found->second;
        tool_totals.insert_or_assign(key,prior.add(row.second.book_value));
    }
    for(const auto& row:next.accounting_totals)row.second.undistributedProfit();
    for(const auto& row:next.inventory_cost)if(!next.quantity(row.first.first,row.first.second,goods_setup_).value() && row.second.value())
        throw std::logic_error("empty inventory retains a cost balance");
}

SettlementService::SettlementService(const ActorRegistry& registry,
                                   const std::map<AccountId, Money>& initial_cash,
                                   SettlementFaultProbe fault_probe, GoodsSetup goods, FiscalSetup fiscal)
    : registry_(registry), state_(std::make_unique<State>()),
      processed_(std::make_unique<ProcessedCommands>()),
      fault_probe_(std::move(fault_probe)), goods_setup_(std::move(goods)), fiscal_setup_(fiscal) {
    if(fiscal.tax_basis_points<0 || fiscal.tax_basis_points>10000)throw std::invalid_argument("invalid fixed income tax rate");
    for (const auto& entry : initial_cash) {
        registry_.account(entry.first);
        state_->cash.emplace(entry);
    }
    state_->initial_total = state_->total();
    for (const auto& recipe : goods_setup_.recipes) {
        if (recipe.first.empty() || recipe.second.inputs.empty() || recipe.second.outputs.empty() ||
            recipe.second.labor_per_batch.value() == 0) {
            throw std::invalid_argument("processing recipe needs inputs, outputs and labor");
        }
        for (const auto* lines : {&recipe.second.inputs, &recipe.second.outputs}) {
            for (const auto& line : *lines) {
                if (!goods_setup_.products.count(line.first) || line.second.value() == 0) {
                    throw std::invalid_argument("invalid recipe product or quantity");
                }
            }
        }
    }
    for (const auto& entry : goods_setup_.balances) {
        registry_.actor(entry.first.first);
        if (!goods_setup_.products.count(entry.first.second)) {
            throw std::invalid_argument("unknown opening product");
        }
    }
    for(const auto& food:goods_setup_.food_units) {
        if(!goods_setup_.products.count(food.first) || !food.second.value() || goods_setup_.tool_products.count(food.first))
            throw std::invalid_argument("food conversion needs catalog product and positive units");
    }
    for (const auto& entry : goods_setup_.labor) {
        if (registry_.actor(entry.first).kind != ActorKind::Business) {
            throw std::invalid_argument("processing labor belongs to a business");
        }
    }
    for (const auto& definition : goods_setup_.tool_products) {
        if (!goods_setup_.products.count(definition.first) || definition.second.durability.value() == 0)
            throw std::invalid_argument("invalid tool definition");
    }
    const auto validateProductionRule = [&](ActorId actor, const DatedProductionRule& rule) {
        const auto& business = registry_.actor(actor);
        const auto tool = goods_setup_.tool_products.find(rule.tool_product);
        constexpr auto max_day = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (business.kind != ActorKind::Business || !business.active || rule.recipe.empty() ||
            !goods_setup_.products.count(rule.product) ||
            tool == goods_setup_.tool_products.end() || !rule.daily_batches.value() || !rule.units_per_batch.value() ||
            !rule.labor_per_assisted_batch.value() || !rule.wear_per_batch.value() ||
            rule.labor_per_assisted_batch.value() > rule.labor_per_manual_batch.value() ||
            rule.wear_per_batch.value() > tool->second.durability.value() ||
            rule.initial_usable_day == 0 || rule.initial_usable_day > max_day ||
            rule.acquisition_delay == 0 || rule.acquisition_delay > max_day) {
            throw std::invalid_argument("invalid production rule");
        }
        rule.units_per_batch.multiply(rule.daily_batches.value());
        rule.labor_per_manual_batch.multiply(rule.daily_batches.value());
    };
    for (const auto& [actor, rule] : goods_setup_.primary_production) {
        validateProductionRule(actor, rule);
        if (goods_setup_.tool_products.count(rule.product) || hasProcessingProduction(actor)) {
            throw std::invalid_argument("natural output cannot be a tool or share its actor with processing");
        }
    }
    const auto validWindow = [](const DatedQuantityLimit& window) {
        return window.first_day > 1 && window.last_day >= window.first_day &&
            window.last_day < static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) &&
            window.normal.value() > 0;
    };
    if (goods_setup_.food_need_window &&
        (!validWindow(*goods_setup_.food_need_window) || !goods_setup_.food_need_window->during.value())) {
        throw std::invalid_argument("invalid food need intervention");
    }
    for (const auto& [actor, window] : goods_setup_.production_windows) {
        if (!hasPrimaryProduction(actor) || !validWindow(window) ||
            std::max(window.normal.value(), window.during.value()) > primaryProductionRule(actor).daily_batches.value()) {
            throw std::invalid_argument("invalid primary production intervention");
        }
    }
    for (const auto& [actor, rule] : goods_setup_.processing_production) {
        validateProductionRule(actor, rule);
        const auto recipe = goods_setup_.recipes.find(rule.recipe);
        if (recipe == goods_setup_.recipes.end() || recipe->second.inputs.empty() || recipe->second.outputs.size() != 1 ||
            !recipe->second.outputs.count(rule.product) || !(recipe->second.outputs.at(rule.product) == rule.units_per_batch) ||
            !(recipe->second.labor_per_batch == rule.labor_per_manual_batch)) {
            throw std::invalid_argument("processing rule and frozen recipe differ");
        }
        for (const auto& [product, units] : recipe->second.inputs) units.multiply(rule.daily_batches.value());
    }
    for (const auto& [merchant, units] : goods_setup_.merchant_units_per_labor) {
        const auto& actor = registry_.actor(merchant);
        const auto& store = registry_.store(registry_.storeFor(merchant));
        if (!actor.active || actor.kind != ActorKind::Business || !store.active || !units.value() ||
            hasPrimaryProduction(merchant) || hasProcessingProduction(merchant)) {
            throw std::invalid_argument("invalid merchant handling rule");
        }
    }
    for (const auto& balance : goods_setup_.balances) {
        if (goods_setup_.tool_products.count(balance.first.second))
            throw std::invalid_argument("tool balances must be derived from ToolId records");
    }
    for (const auto& recipe : goods_setup_.recipes) for (const auto& input : recipe.second.inputs) {
        if (goods_setup_.tool_products.count(input.first))
            throw std::invalid_argument("tools cannot be fungible recipe inputs");
    }
    for (const auto& tool : goods_setup_.tools) {
        const auto def = goods_setup_.tool_products.find(tool.product);
        registry_.actor(tool.owner);
        if (def == goods_setup_.tool_products.end() ||
            !(tool.initial_durability == def->second.durability) ||
            tool.remaining_durability.value() > tool.initial_durability.value() ||
            (tool.state != ToolState::Stored && tool.state != ToolState::Equipped && tool.state != ToolState::Disposed) ||
            ((tool.state == ToolState::Disposed) != (tool.remaining_durability.value() == 0)) ||
            (tool.state == ToolState::Disposed && tool.book_value.value() != 0) ||
            !state_->tools.emplace(tool.id, tool).second)
            throw std::invalid_argument("invalid opening tool record");
        state_->next_tool = std::max(state_->next_tool, tool.id.value() + 1);
    }
    state_->goods = goods_setup_.balances;
    // A Day1 owner-work bootstrap is allowed only with explicit person capacity.
    // It cannot mint anonymous/free employee slots or infer capacity from jobs.
    for(const auto& row:goods_setup_.worker_capacity) {
        if(registry_.actor(row.first).kind!=ActorKind::Person || !registry_.actor(row.first).active)
            throw std::invalid_argument("worker capacity belongs to active person");
        state_->capacities.emplace(std::make_pair(1,row.first),row.second);
    }
    if(!goods_setup_.worker_capacity.empty()) {state_->labor_day=1;state_->labor_initialized=true;}
    for(const auto& row:goods_setup_.labor) {
        if(!row.second.value()) continue;
        const auto& employer=registry_.actor(row.first);
        if(!employer.owner_person_id || !state_->labor_initialized ||
            state_->capacityLeft(*employer.owner_person_id).value()<row.second.value())
            throw std::invalid_argument("initial labor requires bounded explicit owner capacity");
        const auto owner=*employer.owner_person_id;
        state_->labor_slots.emplace(std::make_tuple(1,owner,employer.id),
            LaborSlot{owner,employer.id,1,row.second,row.second,Quantity(0),Quantity(0),Money(0)});
    }
    state_->opening_cash=initial_cash;
    for(const auto& row:initial_cash)state_->accounting_totals[registry_.account(row.first).owner_actor_id].opening_capital=row.second;
    for(const auto& row:goods_setup_.book_values) {
        registry_.actor(row.first.first);
        if(!goods_setup_.products.count(row.first.second) || goods_setup_.tool_products.count(row.first.second) ||
            !state_->quantity(row.first.first,row.first.second,goods_setup_).value())
            throw std::invalid_argument("opening inventory cost needs non-tool owned stock");
        state_->inventory_cost.emplace(row);
        auto& capital=state_->accounting_totals[row.first.first].opening_capital;capital=capital.add(row.second);
    }
    for(const auto& row:goods_setup_.tool_wear_bases)if(!state_->tools.count(row.first))throw std::invalid_argument("unknown tool wear basis");
    for(const auto& row:state_->tools) {
        const auto& tool=row.second;const auto input=goods_setup_.tool_wear_bases.find(tool.id);
        ToolWearBasis basis{tool.book_value,Money(0)};
        if(input!=goods_setup_.tool_wear_bases.end())basis=input->second;
        else if(tool.remaining_durability.value()!=tool.initial_durability.value() && tool.book_value.value())
            throw std::invalid_argument("opening used tool needs original wear basis");
        const auto used=tool.initial_durability.subtract(tool.remaining_durability);
        if(basis.charged.value()>basis.original_cost.value() || !(proportionalCost(basis.original_cost,used,tool.initial_durability)==basis.charged) ||
            !(basis.original_cost.subtract(basis.charged)==tool.book_value))throw std::invalid_argument("inconsistent opening wear basis");
        state_->tool_wear_bases.emplace(tool.id,basis);
        auto& capital=state_->accounting_totals[tool.owner].opening_capital;capital=capital.add(tool.book_value);
    }

    for(const auto& row:goods_setup_.working_reserves) {
        if(registry_.actor(row.first).kind!=ActorKind::Business)throw std::invalid_argument("reserve belongs to business");
        state_->working_reserves.emplace(row);
    }

}

SettlementService::~SettlementService() = default;

void SettlementService::probe(SettlementStage stage) const {
    if (fault_probe_) fault_probe_(stage);
}

Money SettlementService::paidInCapital(ActorId business) const {
    if(registry_.actor(business).kind!=ActorKind::Business)throw std::invalid_argument("capital belongs to business");
    const auto extra=state_->additional_capital.find(business);
    return accounting(business).opening_capital.add(extra==state_->additional_capital.end()?Money(0):extra->second);
}
Money SettlementService::workingReserve(ActorId business) const {
    if(registry_.actor(business).kind!=ActorKind::Business)throw std::invalid_argument("reserve belongs to business");
    const auto found=state_->working_reserves.find(business);return found==state_->working_reserves.end()?Money(0):found->second;
}
Money SettlementService::distributionLimit(ActorId business,std::uint64_t day) const {
    const auto& actor=registry_.actor(business);
    if(actor.kind!=ActorKind::Business || day==0 || day>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        throw std::invalid_argument("distribution requires business and game day");
    if(!actor.active || state_->distributed_days.count({day,business}))return Money(0);
    auto remaining=Money(std::max<std::int64_t>(0,accounting(business).undistributedProfit()));
    for(const auto& row:state_->loans) {
        const auto& loan=row.second;
        if(loan.borrower!=business || loan.state==LoanState::Repaid || loan.state==LoanState::WrittenOff)continue;
        if(day>=loan.due_day && (loan.principal.value() || loan.accrued_interest.value()))return Money(0);
        if(day<loan.last_accrual_day)throw std::invalid_argument("distribution observation precedes loan accrual");
        const auto due=cumulativeLoanInterest(loan.original_principal,loan.rate_basis_points,day-loan.start_day).subtract(loan.total_interest_accrued);
        remaining=remaining.subtract(Money(std::min(remaining.value(),due.value())));
    }
    const auto cash=state_->balance(registry_.accountFor(business).id),reserve=workingReserve(business);
    return Money(std::min(remaining.value(),std::max<std::int64_t>(0,cash.value()-reserve.value())));
}
std::vector<CapitalEntry> SettlementService::capitalHistory() const {return state_->capital_history.copyEntries();}
Money SettlementService::inventoryBookValue(ActorId actor,ProductId product) const {
    registry_.actor(actor);if(!goods_setup_.products.count(product))throw std::out_of_range("unknown cost product");
    return state_->cost(actor,product,goods_setup_);
}
AccountingTotals SettlementService::accounting(ActorId actor) const {
    registry_.actor(actor);const auto found=state_->accounting_totals.find(actor);
    return found==state_->accounting_totals.end()?AccountingTotals{}:found->second;
}
std::vector<AccountingEntry> SettlementService::accountingHistory() const {return state_->accounting_history.copyEntries();}
std::vector<CostEntry> SettlementService::costHistory() const {return state_->cost_history.copyEntries();}
std::int64_t SettlementService::netCashFlow(ActorId actor) const {
    const auto account=registry_.accountFor(actor).id;const auto opening=state_->opening_cash.find(account);
    return checkedSignedAdd(state_->balance(account).value(),-(opening==state_->opening_cash.end()?0:opening->second.value()));
}
Money SettlementService::balance(AccountId account) const {
    registry_.account(account);
    return state_->balance(account);
}

Money SettlementService::totalCash() const { return state_->total(); }
std::uint64_t SettlementService::stateVersion() const noexcept { return state_->version; }
std::size_t SettlementService::processedCount() const noexcept { return processed_->values.size(); }

std::optional<SettlementResult> SettlementService::result(CommandId id) const {
    const auto it = processed_->values.find(id);
    return it == processed_->values.end() ? std::nullopt
        : std::optional<SettlementResult>(it->second.result);
}

Quantity SettlementService::goodsBalance(ActorId actor, ProductId product) const {
    registry_.actor(actor);
    if (!goods_setup_.products.count(product)) throw std::out_of_range("unknown product");
    if (goods_setup_.tool_products.count(product)) {
        std::int64_t count = 0;
        for (const auto& row : state_->tools) if (row.second.owner == actor &&
            row.second.product == product && row.second.state != ToolState::Disposed) count = checkedAdd(count, 1);
        return Quantity(count);
    }
    const auto it = state_->goods.find({actor, product});
    return it == state_->goods.end() ? Quantity(0) : it->second;
}

std::optional<Quantity> SettlementService::foodUnitValue(ProductId product) const {
    const auto found = goods_setup_.food_units.find(product);
    return found == goods_setup_.food_units.end() ? std::nullopt : std::optional<Quantity>(found->second);
}

Quantity SettlementService::saleableQuantity(ActorId seller, ProductId product) const {
    if (!goods_setup_.tool_products.count(product)) return goodsBalance(seller, product);
    registry_.actor(seller);
    std::int64_t count = 0;
    for (const auto& [id, tool] : state_->tools) {
        if (tool.owner == seller && tool.product == product && tool.state == ToolState::Stored &&
            tool.remaining_durability == tool.initial_durability) count = checkedAdd(count, 1);
    }
    return Quantity(count);
}

std::optional<MerchantHandling> SettlementService::merchantHandling(ActorId merchant, std::uint64_t day) const {
    const auto rule = goods_setup_.merchant_units_per_labor.find(merchant);
    if (rule == goods_setup_.merchant_units_per_labor.end()) return std::nullopt;
    const auto& actor = registry_.actor(merchant);
    if (day == 0 || day > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument("invalid merchant handling day");
    }
    const auto found = state_->handling.find({day, merchant});
    const auto handled = found == state_->handling.end() ? Quantity(0) : found->second;
    const auto per_labor = rule->second.value();
    const auto used = foodQuantityCeiling(handled, rule->second);
    const auto spare_used = (per_labor - handled.value() % per_labor) % per_labor;
    const bool open = actor.active && day == state_->labor_day && state_->labor_initialized && !state_->labor_closed;
    const auto left = open ? checkedAdd(checkedMultiply(state_->laborFor(merchant).value(), per_labor), spare_used) : 0;
    return MerchantHandling{handled, Quantity(used), Quantity(left)};
}

IncomeTaxState SettlementService::incomeTax(ActorId person) const {
    if(registry_.actor(person).kind!=ActorKind::Person)throw std::invalid_argument("tax state belongs to person");
    const auto found=state_->income_tax.find(person);return found==state_->income_tax.end()?IncomeTaxState{}:found->second;
}
std::vector<IncomeEntry> SettlementService::incomeHistory() const {return state_->income_history.copyEntries();}
std::vector<IncomeEntry> SettlementService::recentIncome(std::uint64_t first_day) const {
    return state_->income_history.copyRecentSuffix([first_day](const auto& row) { return row.time.day >= first_day; });
}
std::vector<SpendingEntry> SettlementService::spendingHistory() const {return state_->spending_history.copyEntries();}
std::optional<GovernmentBudget> SettlementService::governmentBudget(std::uint64_t day) const {
    const auto found=state_->government_budgets.find(day);
    return found==state_->government_budgets.end()?std::nullopt:std::optional<GovernmentBudget>(found->second);
}
Quantity SettlementService::availableLabor(ActorId actor) const {
    registry_.actor(actor);return state_->laborFor(actor);
}
Quantity SettlementService::remainingCapacity(ActorId worker) const {
    registry_.actor(worker);return state_->capacityLeft(worker);
}
std::optional<Quantity> SettlementService::laborCapacity(ActorId worker, std::uint64_t day) const {
    if (registry_.actor(worker).kind != ActorKind::Person) throw std::invalid_argument("labor capacity needs a person");
    const auto* found = state_->capacities.find({day, worker});
    return found ? std::optional<Quantity>(*found) : std::nullopt;
}
std::vector<LaborSlot> SettlementService::laborSlots() const {
    std::vector<LaborSlot> result;
    for (const auto& day : state_->labor_slots.pages()) {
        for (const auto& row : *day.second) result.push_back(row.second);
    }
    return result;
}
std::vector<LaborEntry> SettlementService::laborHistory() const {return state_->labor_history.copyEntries();}
std::vector<LaborEntry> SettlementService::recentLabor(std::uint64_t first_day) const {
    return state_->labor_history.copyRecentSuffix([first_day](const auto& row) { return row.time.day >= first_day; });
}

std::vector<ToolRecord> SettlementService::productionTools(ActorId actor, ProductId product, std::uint64_t day,
    std::uint64_t initial_usable_day, std::uint64_t acquisition_delay) const {
    registry_.actor(actor);
    if (!initial_usable_day || !acquisition_delay || !goods_setup_.tool_products.count(product) ||
        day != state_->labor_day || !day) throw std::invalid_argument("invalid dated production tool query");
    if (day < initial_usable_day) return {};
    std::set<ToolId> too_recent;
    for (auto row = state_->tool_history.rbegin(); row != state_->tool_history.rend(); ++row) {
        if (row->time.day <= day && day - row->time.day >= acquisition_delay) break;
        if ((row->kind == ToolEntryKind::Created || row->kind == ToolEntryKind::Transferred) && row->owner_after == actor) {
            too_recent.insert(row->tool_id);
        }
    }
    std::vector<ToolRecord> available;
    for (const auto& [id, tool] : state_->tools) {
        if (tool.owner == actor && tool.product == product && tool.state != ToolState::Disposed && !too_recent.count(id)) {
            available.push_back(tool);
        }
    }
    return available;
}

PrimaryProductionPlan SettlementService::planPrimaryProduction(ActorId actor, std::uint64_t day,
                                                                 Quantity desired) const {
    return planDatedProduction(actor, day, 4, desired, primaryProductionRule(actor));
}

DatedProductionPlan SettlementService::planProcessingProduction(ActorId actor, std::uint64_t day,
                                                                  Quantity desired) const {
    return planDatedProduction(actor, day, 6, desired, processingProductionRule(actor));
}

Quantity SettlementService::availableProductionCapacity(ActorId actor, std::uint64_t day,
    const DatedProductionRule& rule) const {
    const auto scheduled = goods_setup_.production_windows.find(actor);
    return scheduled == goods_setup_.production_windows.end() ? rule.daily_batches : scheduled->second.at(day);
}

DatedProductionPlan SettlementService::planDatedProduction(ActorId actor, std::uint64_t day, unsigned phase,
    Quantity desired, const DatedProductionRule& rule) const {
    if (day == 0 || day != state_->labor_day) throw std::invalid_argument("production needs today's labor");
    PrimaryProductionPlan plan{rule.recipe, Quantity(0), Quantity(0), Quantity(0), {}};
    auto remaining_batches = availableProductionCapacity(actor, day, rule);
    if (journal_last_data_ && journal_last_data_->village && journal_last_data_->village->effective_day == day) {
        const auto confirmed = journal_last_data_->village->plans.at(actor).planned_batches;
        remaining_batches = Quantity(std::min(remaining_batches.value(), confirmed.value()));
    }
    for (auto row = state_->goods_history.rbegin(); row != state_->goods_history.rend() && row->time.day == day; ++row) {
        if (row->time.phase == phase && row->actor_id == actor && row->product_id == rule.product &&
            row->kind == GoodsEntryKind::Production) {
            remaining_batches = remaining_batches.subtract(Quantity(row->quantity.value() / rule.units_per_batch.value()));
        }
    }
    plan.remaining_natural_capacity = remaining_batches;
    auto material_capacity = remaining_batches.value();
    if (phase == 6) {
        for (const auto& [product, units] : goods_setup_.recipes.at(rule.recipe).inputs) {
            material_capacity = std::min(material_capacity, goodsBalance(actor, product).value() / units.value());
        }
    }
    plan.remaining_material_capacity = Quantity(material_capacity);
    auto labor = availableLabor(actor).value();
    if (!labor || !desired.value()) return plan;
    auto remaining = std::min(desired.value(), material_capacity);
    if (rule.labor_per_assisted_batch.value() < rule.labor_per_manual_batch.value()) {
        for (const auto& tool : productionTools(actor, rule.tool_product, day, rule.initial_usable_day,
                                                rule.acquisition_delay)) {
            if (!remaining || labor < rule.labor_per_assisted_batch.value()) break;
            const auto id = tool.id;
            const auto count = std::min({remaining, labor / rule.labor_per_assisted_batch.value(),
                                        tool.remaining_durability.value() / rule.wear_per_batch.value()});
            if (!count) continue;
            plan.tool_wear.emplace(id, rule.wear_per_batch.multiply(count));
            plan.batches = plan.batches.add(Quantity(count));
            const auto used = rule.labor_per_assisted_batch.multiply(count);
            plan.labor = plan.labor.add(used);
            labor -= used.value();
            remaining -= count;
        }
    }
    const auto manual = std::min(remaining, labor / rule.labor_per_manual_batch.value());
    plan.batches = plan.batches.add(Quantity(manual));
    plan.labor = plan.labor.add(rule.labor_per_manual_batch.multiply(manual));
    plan.output = rule.units_per_batch.multiply(plan.batches.value());
    return plan;
}

SettlementResult SettlementService::execute(const PlannedProductionCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const CashTransferCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const GoodsProcessingCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const FoodConsumptionCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const GoodsFlowCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const ToolCommand& command) { return executeCommand(command); }
SettlementResult SettlementService::execute(const LoanOriginationCommand& command) { return executeCommand(command); }
SettlementResult SettlementService::execute(const LoanAccrualCommand& command) { return executeCommand(command); }
SettlementResult SettlementService::execute(const LoanRepaymentCommand& command) { return executeCommand(command); }
SettlementResult SettlementService::execute(const TradeCommand& command) { return executeCommand(command); }
Quote SettlementService::quote(QuoteId id) const { return state_->quotes.at(id); }
std::optional<Quote> SettlementService::findQuote(ActorId seller, ProductId product,
                                                std::uint64_t day, TradeChannel channel) const {
    const auto it=state_->quote_keys.find({day,seller,product,channel});
    return it==state_->quote_keys.end()?std::nullopt:std::optional<Quote>(state_->quotes.at(it->second));
}
std::vector<Quote> SettlementService::publicQuotes(std::uint64_t day) const {
    std::vector<Quote> quotes;
    const auto& index = state_->quote_keys;
    auto quote_key = index.lower_bound({day, ActorId(1), ProductId(1), TradeChannel::Retail});
    for (; quote_key != index.end() && std::get<0>(quote_key->first) == day; ++quote_key) {
        const auto& quote = state_->quotes.at(quote_key->second);
        if (registry_.actor(quote.seller).active && (!quote.store || registry_.store(*quote.store).active)) {
            quotes.push_back(quote);
        }
    }
    std::sort(quotes.begin(), quotes.end(), [](const Quote& left, const Quote& right) { return left.id < right.id; });
    return quotes;
}

std::vector<TradeRecord> SettlementService::trades() const { return state_->trades.copyEntries(); }
std::vector<TradeRecord> SettlementService::recentTrades(std::uint64_t first_day) const {
    return state_->trades.copyRecentSuffix([first_day](const auto& row) { return row.time.day >= first_day; });
}
Quote SettlementService::publishQuote(ActorId seller, ProductId product, Money unit_price,
                                      std::uint64_t day, std::uint64_t price_version,
                                      TradeChannel channel, std::optional<StoreId> store) {
    const ExecutionGuard guard(executing_);
    const auto max=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (!day || day>max || !price_version || price_version>max || !unit_price.value() ||
        !goods_setup_.products.count(product)) throw std::invalid_argument("invalid quote price, product or version");
    const auto& actor=registry_.actor(seller);
    if (!actor.active || actor.kind!=ActorKind::Business || !actor.owner_person_id ||
        !registry_.actor(*actor.owner_person_id).active) throw std::invalid_argument("quote needs active business");
    std::optional<StoreId> registered;
    try { registered=registry_.storeFor(seller); } catch(const std::out_of_range&) {}
    if (store!=registered) throw std::invalid_argument("quote store must match registered seller");
    if (store && (!registry_.store(*store).active || registry_.store(*store).operator_business_id!=seller))
        throw std::invalid_argument("quote store inactive or unrelated");
    switch(channel) {
    case TradeChannel::Retail: if(!store) throw std::invalid_argument("retail quote needs store"); break;
    case TradeChannel::Wholesale: if(store) throw std::invalid_argument("wholesale quote needs producer"); break;
    case TradeChannel::ProducerInput: break;
    default: throw std::invalid_argument("unknown trade channel");
    }
    if (journal_last_data_ && journal_last_data_->village && journal_last_data_->village->effective_day == day) {
        const auto& book = journal_last_data_->village->prices;
        const auto published = std::find_if(book.begin(), book.end(), [&](const NextQuoteData& row) {
            return row.seller == seller && row.product == product && row.channel == channel;
        });
        if (published == book.end() || !(published->price == unit_price) || price_version != day) {
            throw std::invalid_argument("intraday quote differs from the committed previous-day book");
        }
    }
    if (const auto previous=findQuote(seller,product,day,channel)) {
        if (!(previous->unit_price==unit_price) || previous->price_version!=price_version || previous->store!=store)
            throw std::invalid_argument("published intraday quote is immutable");
        return *previous;
    }
    if(state_->next_quote>max) throw std::overflow_error("quote IDs exhausted");
    auto candidate=std::make_unique<State>(*state_);
    Quote result{QuoteId(candidate->next_quote++),seller,product,unit_price,day,price_version,channel,store};
    candidate->quotes.emplace(result.id,result);
    candidate->quote_keys.emplace(std::make_tuple(day,seller,product,channel),result.id);
    if (journal_ || replay_record_) {
        requireJournalDay(day);
        journal_wire::Writer wire;
        wire.put(result);
        appendJournal(JournalKind::Quote, wire.bytes());
        beforeStatePublish();
    }
    state_.swap(candidate);
    afterStatePublish();
    return result;
}
SettlementResult SettlementService::execute(const FoodIntentCommand& c) { return executeCommand(c); }
SettlementResult SettlementService::execute(const ProductIntentCommand& c) { return executeCommand(c); }
SettlementResult SettlementService::execute(const PurchaseOrderCommand& c) { return executeCommand(c); }
SettlementResult SettlementService::execute(const CancelPurchaseOrderCommand& c) { return executeCommand(c); }
PurchaseIntent SettlementService::intent(IntentId id) const { return state_->intents.at(id); }
PurchaseOrder SettlementService::order(OrderId id) const { return state_->orders.at(id); }
std::optional<PurchaseIntent> SettlementService::foodIntent(ActorId actor,std::uint64_t day) const {
    const auto it=state_->intent_keys.find({day,actor,{}});
    return it==state_->intent_keys.end()?std::nullopt:std::optional<PurchaseIntent>(state_->intents.at(it->second));
}
std::optional<PurchaseIntent> SettlementService::productIntent(ActorId actor,std::uint64_t day,ProductId product) const {
    const auto it=state_->intent_keys.find({day,actor,product});
    return it==state_->intent_keys.end()?std::nullopt:std::optional<PurchaseIntent>(state_->intents.at(it->second));
}
Quantity SettlementService::foodDemand(IntentId id) const {
    const auto& intent=state_->intents.at(id);
    auto result=intent.fulfilled;
    if(intent.current_plan) {
        const auto& order=state_->orders.at(*intent.current_plan);
        const auto& quote=state_->quotes.at(order.quote_id);
        result=result.add(cappedFoodCredit(order.planned_quantity,*State::unitValue(intent,quote.product,goods_setup_),intent.remainingNeed()));
    }
    return result;
}
Quantity SettlementService::productDemand(ProductId product,std::uint64_t day) const {
    return state_->demand(product,day);
}
std::vector<PurchaseOrderHistoryEntry> SettlementService::orderHistory() const {return state_->order_history.copyEntries();}
std::vector<PurchaseOrderHistoryEntry> SettlementService::recentOrderHistory(std::uint64_t first_day) const {
    return state_->order_history.copyRecentSuffix([first_day](const auto& row) { return row.event.time.day >= first_day; });
}
SettlementResult SettlementService::execute(const CapitalCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const BusinessFinanceCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const IncomePaymentCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const GovernmentBudgetCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const GovernmentSpendCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const LaborDayCommand& c) {return executeCommand(c);}
SettlementResult SettlementService::execute(const EmploymentCommand& c) {return executeCommand(c);}
LoanRecord SettlementService::loan(LoanId id) const { return state_->loans.at(id); }
std::vector<LoanRecord> SettlementService::loans() const {
    std::vector<LoanRecord> result;
    for (const auto& row : state_->loans) result.push_back(row.second);
    return result;
}
std::vector<LoanEntry> SettlementService::loanHistory() const { return state_->loan_history.copyEntries(); }
ToolRecord SettlementService::tool(ToolId id) const { return state_->tools.at(id); }
std::vector<ToolRecord> SettlementService::tools() const {
    std::vector<ToolRecord> result;
    for (const auto& row : state_->tools) result.push_back(row.second);
    return result;
}
std::vector<ToolEntry> SettlementService::toolHistory() const { return state_->tool_history.copyEntries(); }
Money SettlementService::toolBookValue(ActorId actor, ProductId product) const {
    registry_.actor(actor);
    if (!goods_setup_.tool_products.count(product)) throw std::out_of_range("not a tool product");
    Money sum(0);
    for (const auto& row : state_->tools) if (row.second.owner == actor &&
        row.second.product == product && row.second.state != ToolState::Disposed) sum = sum.add(row.second.book_value);
    return sum;
}

std::vector<GoodsEntry> SettlementService::goodsHistory() const {
    return state_->goods_history.copyEntries();
}

template <typename Command>
SettlementResult SettlementService::executeCommand(const Command& command) {
    const ExecutionGuard guard(executing_);
    const auto rejected = [&](SettlementReason reason) {
        return SettlementResult{command.command_id, SettlementStatus::Rejected,
                                reason, state_->version, state_->version, Money(0)};
    };
    // Replay precedes state-version/time/registry checks: the original result
    // remains authoritative even if assets or actor activity have since changed.
    const auto previous = processed_->values.find(command.command_id);
    if (previous != processed_->values.end()) {
        const auto* stored = std::get_if<Command>(&previous->second.command);
        return stored && sameRequest(*stored, command)
            ? previous->second.result : rejected(SettlementReason::IdConflict);
    }

    const auto publish = [&](std::unique_ptr<State> candidate,
                             SettlementResult result) {
        ProcessedCommands prepared;
        prepared.values.emplace(command.command_id, ProcessedCommands::Record{command, result});
        probe(SettlementStage::BeforePublish);
        // All copying, allocation, arithmetic and diagnostics finish first.
        if (journal_ || replay_record_) {
            publishJournalCommand(*candidate, prepared, command.command_id);
            beforeStatePublish();
        }
        // Moving a prepared node between equal allocators needs no allocation.
        // Asset and result publication have no intervening observers or probes.
        processed_->values.insert(prepared.values.extract(prepared.values.begin()));
        state_.swap(candidate);
        afterStatePublish();
        return result;
    };
    const auto reject = [&](SettlementReason reason) {
        auto candidate=std::make_unique<State>(*state_);
        auto result=rejected(reason);
        if constexpr(std::is_same_v<Command,PurchaseOrderCommand>) {
            candidate->recordOrder(command,result,registry_,goods_setup_);
        } else if constexpr(std::is_same_v<Command,CancelPurchaseOrderCommand>) {
            const auto* found = candidate->orders.find(command.order_id);
            if (found && candidate->intents.at(found->intent_id).actor == command.actor_id) {
                result.order_id = found->id;
                result.intent_id = found->intent_id;
                result.intent_version = candidate->intents.at(found->intent_id).revision;
            }
        }
        return publish(std::move(candidate),result);
    };
    if (!validRequestHash(command.request_hash)) {
        return reject(SettlementReason::InvalidRequest);
    }
    if (command.expected_state_version != state_->version) {
        return reject(SettlementReason::StaleState);
    }
    if (command.time.day == 0 || command.time.sequence_in_day == 0 ||
        (state_->last_time && !follows(command.time, *state_->last_time))) {
        return reject(SettlementReason::InvalidTime);
    }
    if (state_->version == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return reject(SettlementReason::VersionOverflow);
    }

    // Unknown references are economic rejections; no map insertion can create
    // an unregistered account or imply ownership of another actor's funds.
    const auto validateSource = [&]() {
        try {
            const auto& actor = registry_.actor(command.actor_id);
            if constexpr (std::is_same_v<Command, CashTransferCommand>) {
                if (registry_.account(command.source_account).owner_actor_id != actor.id) {
                    return SettlementReason::Unauthorized;
                }
            } else if constexpr (std::is_same_v<Command, GoodsProcessingCommand> ||
                                 std::is_same_v<Command, PlannedProductionCommand>) {
                if (actor.kind != ActorKind::Business) return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, LoanOriginationCommand> ||
                                 std::is_same_v<Command, LoanAccrualCommand>) {
                if (actor.kind != ActorKind::Lender) return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, LoanRepaymentCommand> ||
                                 std::is_same_v<Command, TradeCommand> || std::is_same_v<Command,ProductIntentCommand> ||
                                 std::is_same_v<Command,PurchaseOrderCommand> || std::is_same_v<Command,CancelPurchaseOrderCommand>) {
                if (actor.kind != ActorKind::Person && actor.kind != ActorKind::Business)
                    return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command,CapitalCommand>) {
                if(actor.kind!=ActorKind::Person && actor.kind!=ActorKind::Business)return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command,IncomePaymentCommand> || std::is_same_v<Command,BusinessFinanceCommand>) {
                if(actor.kind!=ActorKind::Business)return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command,LaborDayCommand> || std::is_same_v<Command,GovernmentBudgetCommand> || std::is_same_v<Command,GovernmentSpendCommand>) {
                if(actor.kind!=ActorKind::Government)return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command,EmploymentCommand>) {
                if(actor.kind!=ActorKind::Business && actor.kind!=ActorKind::Government)return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, FoodIntentCommand> || std::is_same_v<Command, FoodConsumptionCommand>) {
                if(actor.kind!=ActorKind::Person) return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, GoodsFlowCommand>) {
                if (command.kind == GoodsFlowKind::Production && actor.kind != ActorKind::Business)
                    return SettlementReason::Unauthorized;
            }
            // Closed business metadata and its account are retained so debts can
            // still be settled; closure cannot erase the repayment obligation.
            if (!actor.active && !std::is_same_v<Command, LoanRepaymentCommand> &&
                !std::is_same_v<Command,CancelPurchaseOrderCommand>)
                return SettlementReason::InactiveActor;
            if constexpr(std::is_same_v<Command,CashTransferCommand>) {
                if(actor.kind!=ActorKind::Person)return SettlementReason::Unauthorized;
                for(const auto& payment:command.payments)
                    if(registry_.actor(registry_.account(payment.account_id).owner_actor_id).kind==ActorKind::Business)
                        return SettlementReason::Unauthorized;
            }
            const auto controller = actor.kind == ActorKind::Person
                ? std::optional<ActorId>(actor.id) : actor.owner_person_id;
            if (controller != command.controller_person_id) {
                return SettlementReason::Unauthorized;
            }
            if (controller) {
                const auto& person = registry_.actor(*controller);
                if (!person.active || person.kind != ActorKind::Person) {
                    return SettlementReason::Unauthorized;
                }
            }
            return SettlementReason::None;
        } catch (const std::out_of_range&) {
            return SettlementReason::InvalidReference;
        }
    };
    const auto sourceReason = validateSource();
    if (sourceReason != SettlementReason::None) return reject(sourceReason);

    Money total(0);
    std::optional<LoanId> loan_id;
    std::optional<IntentId> intent_id;
    std::optional<OrderId> order_id;
    Quantity filled_quantity(0);
    SettlementReason success_reason = SettlementReason::None;
    auto status = SettlementStatus::Succeeded;
    auto candidate = std::make_unique<State>(*state_);
    const auto payIncome = [&](ActorId payer,ActorId recipient,Money gross,IncomeKind kind) {
        const auto prior=candidate->income_tax.find(recipient);
        const auto previous=prior==candidate->income_tax.end()?IncomeTaxState{}:prior->second;
        const auto split=splitIncomeTax(previous.income,previous.tax,gross,fiscal_setup_.tax_basis_points);
        const auto source=registry_.accountFor(payer).id,destination=registry_.accountFor(recipient).id;
        const auto treasury=registry_.accountFor(registry_.institution(ActorKind::Government)).id;
        candidate->cash.insert_or_assign(source,candidate->balance(source).subtract(gross));probe(SettlementStage::AfterDebit);
        candidate->cash.insert_or_assign(destination,candidate->balance(destination).add(split.net));probe(SettlementStage::AfterCredit);
        candidate->cash.insert_or_assign(treasury,candidate->balance(treasury).add(split.tax));
        candidate->income_tax.insert_or_assign(recipient,IncomeTaxState{split.cumulative_income,split.cumulative_tax});
        candidate->income_history.push_back({command.command_id,command.time,kind,payer,recipient,gross,split.net,split.tax,
            split.cumulative_income,split.cumulative_tax});
    };
    const auto allocateSlot = [&](ActorId employer,ActorId worker,Quantity units,Money wage) {
        candidate->laborFor(employer).add(units);
        const auto key=std::make_tuple(command.time.day,worker,employer);
        if (!candidate->labor_slots.find(key)) candidate->labor_slots.emplace(key,LaborSlot{worker,employer,
            command.time.day,units,units,Quantity(0),Quantity(0),wage});
        else {
            auto& slot = candidate->labor_slots.edit(key);
            slot.granted = slot.granted.add(units);
            slot.remaining = slot.remaining.add(units);
            slot.paid_wage = slot.paid_wage.add(wage);
        }
        candidate->labor_history.push_back({command.command_id,command.time,LaborEntryKind::Allocated,worker,employer,units,wage});
    };
    const auto recordGoods = [&](ActorId actor, ProductId product,
                                 GoodsEntryKind kind, Quantity quantity) {
        candidate->goods_history.push_back({command.command_id, command.time,
                                            actor, product, kind, quantity});
    };
    const auto toolEntry = [&](const ToolRecord& before, const ToolRecord& after, ToolEntryKind kind) {
        candidate->tool_history.push_back({command.command_id, command.time, before.id, kind,
            before.owner, after.owner, before.remaining_durability, after.remaining_durability});
    };
    const auto wearTool = [&](ToolRecord& tool, Quantity wear) {
        const auto before = tool;
        tool.remaining_durability = tool.remaining_durability.subtract(wear);
        toolEntry(before, tool, ToolEntryKind::Worn);
        if (!tool.remaining_durability.value()) {
            tool.state = ToolState::Disposed;
            tool.book_value = Money(0);
            toolEntry(tool, tool, ToolEntryKind::Broken);
            recordGoods(tool.owner, tool.product, GoodsEntryKind::Disposal, Quantity(1));
        }
    };
    const auto createTools = [&](ActorId owner, ProductId product, Quantity count) {
        const auto max = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (static_cast<std::uint64_t>(count.value()) > max - candidate->next_tool + 1)
            return SettlementReason::AmountOverflow;
        const auto durability = goods_setup_.tool_products.at(product).durability;
        for (std::int64_t i = 0; i < count.value(); ++i) {
            ToolRecord tool{ToolId(candidate->next_tool++), owner, product, durability, durability, Money(0)};
            candidate->tools.emplace(tool.id, tool);
            auto before = tool;
            before.remaining_durability = Quantity(0);
            toolEntry(before, tool, ToolEntryKind::Created);
        }
        return SettlementReason::None;
    };
    const auto transferTools = [&](ActorId seller, ActorId buyer, ProductId product, Quantity count,
                                   std::optional<Money> price) {
        std::vector<ToolId> selected;
        for (const auto& row : candidate->tools) {
            const auto& tool = row.second;
            if (tool.owner == seller && tool.product == product && tool.state == ToolState::Stored &&
                tool.remaining_durability == tool.initial_durability) {
                selected.push_back(tool.id);
                if (selected.size() == static_cast<std::uint64_t>(count.value())) break;
            }
        }
        if (selected.size() != static_cast<std::uint64_t>(count.value())) return SettlementReason::UsedTool;
        for (std::size_t i = 0; i < selected.size(); ++i) {
            auto& tool = candidate->tools.at(selected[i]);
            const auto before = tool;
            tool.owner = buyer;
            if (price) tool.book_value = Money(price->value() / count.value() +
                (static_cast<std::int64_t>(i) < price->value() % count.value() ? 1 : 0));
            toolEntry(before, tool, ToolEntryKind::Transferred);
        }
        return SettlementReason::None;
    };
    const auto changeLoanState = [&](LoanRecord& loan, LoanState after) {
        if (loan.state == after) return;
        candidate->loan_history.push_back({command.command_id,command.time,loan.id,
            LoanEntryKind::StateChanged,loan.principal,Money(0),loan.state,after});
        loan.state = after;
    };
    const auto accrueLoan = [&](LoanRecord& loan) {
        if (loan.state == LoanState::Repaid || loan.state == LoanState::WrittenOff) return SettlementReason::None;
        if (command.time.day < loan.last_accrual_day) return SettlementReason::InvalidTime;
        const auto interest = cumulativeLoanInterest(loan.original_principal,loan.rate_basis_points,
            command.time.day - loan.start_day);
        const auto delta = interest.subtract(loan.total_interest_accrued);
        loan.accrued_interest = loan.accrued_interest.add(delta);
        loan.total_interest_accrued = interest;
        loan.last_accrual_day = command.time.day;
        if (command.time.day >= loan.due_day)
            changeLoanState(loan,command.time.day == loan.due_day ? LoanState::Due : LoanState::Overdue);
        if (delta.value()) candidate->loan_history.push_back({command.command_id,command.time,loan.id,
            LoanEntryKind::InterestAccrued,loan.principal,delta});
        return SettlementReason::None;
    };
    const auto consumeLabor = [&](ActorId employer,Quantity units) {
        if(!units.value()) return SettlementReason::InvalidRequest;
        if(candidate->labor_day!=command.time.day || !candidate->labor_initialized || candidate->labor_closed)
            return SettlementReason::InsufficientLabor;
        if(candidate->laborFor(employer).value()<units.value())return SettlementReason::InsufficientLabor;
        auto remaining=units;
        const auto active_slots = candidate->labor_slots.pages().at(command.time.day);
        for (const auto& row : *active_slots) {
            if (row.second.employer != employer || !row.second.remaining.value()) continue;
            auto& slot = candidate->labor_slots.edit(row.first);
            const Quantity used(std::min(remaining.value(),slot.remaining.value()));
            slot.remaining=slot.remaining.subtract(used);slot.consumed=slot.consumed.add(used);
            candidate->labor_history.push_back({command.command_id,command.time,LaborEntryKind::Consumed,
                slot.worker,slot.employer,used,Money(0)});
            remaining=remaining.subtract(used);if(!remaining.value())break;
        }
        if(remaining.value())throw std::logic_error("labor aggregate disagrees with person slots");
        return SettlementReason::None;
    };
    const auto convertGoods = [&](const std::map<ProductId, Quantity>& inputs, const std::map<ProductId, Quantity>& outputs) {
        for (const auto& input : inputs) {
            const auto before = goodsBalance(command.actor_id, input.first);
            if (input.second.value() > before.value()) return SettlementReason::InsufficientGoods;
            candidate->goods.insert_or_assign({command.actor_id, input.first}, before.subtract(input.second));
            recordGoods(command.actor_id, input.first, GoodsEntryKind::Input, input.second);
            probe(SettlementStage::AfterInput);
        }
        for (const auto& output : outputs) {
            const auto key = std::make_pair(command.actor_id, output.first);
            const auto it = candidate->goods.find(key);
            const auto before = it == candidate->goods.end() ? Quantity(0) : it->second;
            Quantity after(0);
            try {
                after = before.add(output.second);
            } catch (const std::overflow_error&) {
                return SettlementReason::AmountOverflow;
            }
            if (goods_setup_.tool_products.count(output.first)) {
                const auto reason = createTools(command.actor_id, output.first, output.second);
                if (reason != SettlementReason::None) return reason;
            } else candidate->goods.insert_or_assign(key, after);
            recordGoods(command.actor_id, output.first, GoodsEntryKind::Production, output.second);
            probe(SettlementStage::AfterOutput);
        }
        return SettlementReason::None;
    };
    const auto advanceHandling = [&](ActorId merchant, const MerchantHandling& before, Quantity quantity) {
        const auto key = std::make_pair(command.time.day, merchant);
        const auto after = before.handled.add(quantity);
        const auto used = Quantity(foodQuantityCeiling(after, goods_setup_.merchant_units_per_labor.at(merchant)));
        const auto delta = used.subtract(before.labor_used);
        if (delta.value()) {
            const auto reason = consumeLabor(merchant, delta);
            if (reason != SettlementReason::None) return reason;
        }
        candidate->handling.insert_or_assign(key, after);
        return SettlementReason::None;
    };
    if constexpr (std::is_same_v<Command, TradeCommand> || std::is_same_v<Command,PurchaseOrderCommand>) {
        if (!command.quantity.value()) return reject(SettlementReason::InvalidRequest);
        const auto found=state_->quotes.find(command.quote_id);
        if(found==state_->quotes.end()) return reject(SettlementReason::InvalidReference);
        const auto& quote=found->second;
        auto payment_limit=command.max_payment;
        if constexpr(std::is_same_v<Command,PurchaseOrderCommand>) {
            const auto* intent = state_->intents.find(command.intent_id);
            if(!intent) return reject(SettlementReason::InvalidReference);
            if(intent->actor!=command.actor_id) return reject(SettlementReason::Unauthorized);
            if(intent->day!=command.time.day) return reject(SettlementReason::ExpiredIntent);
            if(intent->revision!=command.intent_version) return reject(SettlementReason::StaleIntent);
            const auto conversion=State::unitValue(*intent,quote.product,goods_setup_);
            if(!conversion) return reject(SettlementReason::InvalidRequest);
            if(command.quantity.value()>intent->remainingUnits().value() ||
                command.quantity.value()>foodQuantityCeiling(intent->remainingNeed(),*conversion))
                return reject(SettlementReason::IntentLimit);
            payment_limit=Money(std::min(command.max_payment.value(),intent->remainingBudget().value()));
        } else if((goods_setup_.food_units.count(quote.product) &&
                  state_->intent_keys.count({command.time.day,command.actor_id,{}})) ||
                  state_->intent_keys.count({command.time.day,command.actor_id,quote.product})) {
            return reject(SettlementReason::IntentRequired);
        }
        if(quote.day!=command.time.day) return reject(SettlementReason::ExpiredQuote);
        if(quote.price_version!=command.price_version) return reject(SettlementReason::StaleQuote);
        if(quote.seller==command.actor_id) return reject(SettlementReason::SelfTrade);
        bool buyer_merchant=false;
        try { registry_.storeFor(command.actor_id); buyer_merchant=true; } catch(const std::out_of_range&) {}
        const auto buyer_kind=registry_.actor(command.actor_id).kind;
        if ((quote.channel==TradeChannel::Retail && buyer_kind!=ActorKind::Person) ||
            (quote.channel==TradeChannel::Wholesale && (buyer_kind!=ActorKind::Business || !buyer_merchant)) ||
            (quote.channel==TradeChannel::ProducerInput && (buyer_kind!=ActorKind::Business || buyer_merchant)))
            return reject(SettlementReason::TradeFlowNotAllowed);
        if(!registry_.actor(quote.seller).active) return reject(SettlementReason::InactiveActor);
        if(quote.store && !registry_.store(*quote.store).active) return reject(SettlementReason::InactiveActor);
        try { quote.unit_price.multiply(command.quantity.value()); }
        catch(const std::overflow_error&) { return reject(SettlementReason::AmountOverflow); }
        const auto source=registry_.accountFor(command.actor_id).id;
        const auto destination=registry_.accountFor(quote.seller).id;
        const auto affordable=std::min(candidate->balance(source).value(),payment_limit.value())/quote.unit_price.value();
        const auto owned=goodsBalance(quote.seller,quote.product);
        const auto available=saleableQuantity(quote.seller,quote.product).value();
        const bool is_tool=goods_setup_.tool_products.count(quote.product);
        std::optional<MerchantHandling> buyer_handling, seller_handling;
        try {
            buyer_handling = merchantHandling(command.actor_id, command.time.day);
            seller_handling = merchantHandling(quote.seller, command.time.day);
        } catch (const std::overflow_error&) {
            return reject(SettlementReason::AmountOverflow);
        }
        if ((buyer_handling && command.time.phase != 7) ||
            (seller_handling && command.time.phase != (quote.channel == TradeChannel::Retail ? 8 : 5))) {
            return reject(SettlementReason::TradeFlowNotAllowed);
        }
        const auto capped = std::min(buyer_handling ? buyer_handling->remaining.value() : command.quantity.value(),
                                    seller_handling ? seller_handling->remaining.value() : command.quantity.value());
        if (!command.allow_partial) {
            if(affordable<command.quantity.value()) return reject(SettlementReason::InsufficientFunds);
            if(available<command.quantity.value()) return reject(is_tool && owned.value()>=command.quantity.value()
                ? SettlementReason::UsedTool:SettlementReason::InsufficientGoods);
            if(capped<command.quantity.value()) return reject(SettlementReason::HandlingLimit);
        }
        const auto quantity=std::min({command.quantity.value(),affordable,available,capped});
        if (!quantity) {
            if (!affordable) return reject(SettlementReason::InsufficientFunds);
            if (!available) return reject(is_tool && owned.value() ? SettlementReason::UsedTool : SettlementReason::InsufficientGoods);
            return reject(SettlementReason::HandlingLimit);
        }
        if (quantity < command.quantity.value() && quantity == capped) success_reason = SettlementReason::HandlingLimit;
        filled_quantity=Quantity(quantity);
        try {
            if (buyer_handling) {
                const auto reason = advanceHandling(command.actor_id, *buyer_handling, filled_quantity);
                if (reason != SettlementReason::None) return reject(reason);
            }
            if (seller_handling) {
                const auto reason = advanceHandling(quote.seller, *seller_handling, filled_quantity);
                if (reason != SettlementReason::None) return reject(reason);
            }
        } catch (const std::overflow_error&) {
            return reject(SettlementReason::AmountOverflow);
        }
        total=quote.unit_price.multiply(quantity);
        std::vector<ToolId> ids;
        if(is_tool) {
            const auto begin=candidate->tool_history.size();
            const auto reason=transferTools(quote.seller,command.actor_id,quote.product,filled_quantity,total);
            if(reason!=SettlementReason::None) return reject(reason);
            for(std::size_t i=begin;i<candidate->tool_history.size();++i) ids.push_back(candidate->tool_history[i].tool_id);
        } else {
            try {
                candidate->goods.insert_or_assign({quote.seller,quote.product},owned.subtract(filled_quantity));
                candidate->goods.insert_or_assign({command.actor_id,quote.product},
                    goodsBalance(command.actor_id,quote.product).add(filled_quantity));
            } catch(const std::overflow_error&) { return reject(SettlementReason::AmountOverflow); }
        }
        recordGoods(quote.seller,quote.product,GoodsEntryKind::Delivery,filled_quantity);
        recordGoods(command.actor_id,quote.product,GoodsEntryKind::Receipt,filled_quantity);
        probe(SettlementStage::AfterInput);
        candidate->cash.insert_or_assign(source,candidate->balance(source).subtract(total));
        probe(SettlementStage::AfterDebit);
        candidate->cash.insert_or_assign(destination,candidate->balance(destination).add(total));
        probe(SettlementStage::AfterCredit);
        if(candidate->next_trade>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return reject(SettlementReason::AmountOverflow);
        candidate->trades.push_back({EventId(candidate->next_trade++),command.command_id,command.time,quote.id,
            command.actor_id,quote.seller,quote.product,filled_quantity,quote.unit_price,total,std::move(ids)});
        if(quantity<command.quantity.value()) status=SettlementStatus::PartiallySucceeded;
    } else if constexpr(std::is_same_v<Command,CapitalCommand>) {
        if(command.action==CapitalAction::Return)return reject(SettlementReason::CapitalReturnDisabled);
        if(command.action!=CapitalAction::Contribute || !command.amount.value())return reject(SettlementReason::InvalidRequest);
        try {
            const auto& business=registry_.actor(command.business);
            if(business.kind!=ActorKind::Business || registry_.actor(command.actor_id).kind!=ActorKind::Person ||
                !business.owner_person_id || *business.owner_person_id!=command.actor_id)return reject(SettlementReason::Unauthorized);
            if(!business.active)return reject(SettlementReason::InactiveActor);
        } catch(const std::out_of_range&) {return reject(SettlementReason::InvalidReference);}
        const auto source=registry_.accountFor(command.actor_id).id,destination=registry_.accountFor(command.business).id;
        if(candidate->balance(source).value()<command.amount.value())return reject(SettlementReason::InsufficientFunds);
        try {
            const auto prior=candidate->additional_capital.find(command.business);
            const auto extra=(prior==candidate->additional_capital.end()?Money(0):prior->second).add(command.amount);
            const auto paid=accounting(command.business).opening_capital.add(extra);
            candidate->additional_capital.insert_or_assign(command.business,extra);
            candidate->cash.insert_or_assign(source,candidate->balance(source).subtract(command.amount));probe(SettlementStage::AfterDebit);
            candidate->cash.insert_or_assign(destination,candidate->balance(destination).add(command.amount));probe(SettlementStage::AfterCredit);
            candidate->capital_history.push_back({command.command_id,command.time,command.actor_id,command.business,command.amount,paid});
        } catch(const std::overflow_error&) {return reject(SettlementReason::AmountOverflow);}
        total=command.amount;
    } else if constexpr(std::is_same_v<Command,BusinessFinanceCommand>) {
        const auto key = std::make_pair(command.time.day, command.actor_id);
        const bool before_distribution = command.time.phase == 11 && journal_open_day_ == command.time.day &&
            !candidate->distributed_days.count(key) &&
            (hasPrimaryProduction(command.actor_id) || hasProcessingProduction(command.actor_id) ||
             goods_setup_.merchant_units_per_labor.count(command.actor_id));
        if (command.time.phase != 1 && !before_distribution) return reject(SettlementReason::InvalidRequest);
        if (before_distribution && command.working_reserve.value() >
            candidate->balance(registry_.accountFor(command.actor_id).id).value()) {
            return reject(SettlementReason::InsufficientFunds);
        }
        const auto existing=candidate->finance_days.find(key);
        if(existing!=candidate->finance_days.end() && !(existing->second==command.working_reserve))return reject(SettlementReason::InvalidRequest);
        candidate->finance_days.emplace(key,command.working_reserve);
        candidate->working_reserves.insert_or_assign(command.actor_id,command.working_reserve);
        probe(SettlementStage::AfterInput);
    } else if constexpr(std::is_same_v<Command,IncomePaymentCommand>) {
        const auto& payer=registry_.actor(command.actor_id);
        if(command.time.phase!=11 || !command.gross.value())return reject(SettlementReason::InvalidRequest);
        if(!payer.owner_person_id || *payer.owner_person_id!=command.recipient || !registry_.actor(command.recipient).active)
            return reject(SettlementReason::Unauthorized);
        if(candidate->distributed_days.count({command.time.day,payer.id}))return reject(SettlementReason::DistributionAlreadyDone);
        for(const auto& row:candidate->loans) {
            const auto& loan=row.second;
            if(loan.borrower==payer.id && command.time.day>=loan.due_day && loan.state!=LoanState::WrittenOff &&
                (loan.principal.value() || loan.accrued_interest.value()))return reject(SettlementReason::OutstandingDueDebt);
        }
        if(command.gross.value()>distributionLimit(payer.id,command.time.day).value())return reject(SettlementReason::DistributionLimit);
        for(auto& row:candidate->loans)if(row.second.borrower==payer.id) {
            const auto reason=accrueLoan(row.second);if(reason!=SettlementReason::None)return reject(reason);
        }
        if(candidate->balance(registry_.accountFor(payer.id).id).value()<command.gross.value())return reject(SettlementReason::InsufficientFunds);
        try {payIncome(payer.id,command.recipient,command.gross,IncomeKind::ProfitDistribution);}
        catch(const std::overflow_error&) {return reject(SettlementReason::AmountOverflow);}
        candidate->distributed_days.emplace(command.time.day,payer.id);
        total=command.gross;
    } else if constexpr(std::is_same_v<Command,GovernmentBudgetCommand>) {
        if(command.time.phase!=1 || candidate->government_budgets.count(command.time.day))return reject(SettlementReason::InvalidRequest);
        std::set<std::pair<SpendingKind,ActorId>> unique;
        for(const auto& r:command.requests) {
            if(!r.amount.value() || r.need<0 || !unique.emplace(r.kind,r.recipient).second)return reject(SettlementReason::InvalidRequest);
            try {
                const auto& recipient=registry_.actor(r.recipient);
                if(!recipient.active)return reject(SettlementReason::InactiveActor);
                if((r.kind==SpendingKind::LifeSupport || r.kind==SpendingKind::PublicWage) && recipient.kind!=ActorKind::Person)
                    return reject(SettlementReason::Unauthorized);
                if(r.kind==SpendingKind::BusinessSubsidy && recipient.kind!=ActorKind::Business)return reject(SettlementReason::Unauthorized);
                if(r.kind!=SpendingKind::LifeSupport && r.kind!=SpendingKind::PublicWage && r.kind!=SpendingKind::BusinessSubsidy)
                    return reject(SettlementReason::InvalidRequest);
            } catch(const std::out_of_range&) {return reject(SettlementReason::InvalidReference);}
        }
        auto requests=command.requests;
        std::map<std::pair<SpendingKind,std::int64_t>,std::vector<ActorId>> groups;
        for(const auto& r:requests)groups[{r.kind,r.need}].push_back(r.recipient);
        for(auto& group:groups)std::sort(group.second.begin(),group.second.end());
        const auto rank=[&](const SpendingRequest& request) {
            const auto& recipients=groups.at({request.kind,request.need});
            const auto index=static_cast<std::size_t>(std::lower_bound(recipients.begin(),recipients.end(),request.recipient)-recipients.begin());
            return (index+recipients.size()-(command.time.day-1)%recipients.size())%recipients.size();
        };
        std::sort(requests.begin(),requests.end(),[&](const auto& a,const auto& b){
            if(a.kind!=b.kind)return a.kind<b.kind;
            if(a.need!=b.need)return a.need>b.need;
            return rank(a)<rank(b);
        });
        const auto openingAt=candidate->government_opening_cash.find(command.time.day);
        if(openingAt==candidate->government_opening_cash.end())return reject(SettlementReason::InvalidRequest);
        const auto opening=openingAt->second;
        candidate->government_budgets.emplace(command.time.day,GovernmentBudget{command.time.day,opening,command.daily_limit,
            Money(std::min(opening.value(),command.daily_limit.value())),Money(0),std::move(requests),false});
        probe(SettlementStage::AfterInput);
    } else if constexpr(std::is_same_v<Command,GovernmentSpendCommand>) {
        const auto found=candidate->government_budgets.find(command.time.day);
        if(command.time.phase!=2 || found==candidate->government_budgets.end() || found->second.executed)
            return reject(SettlementReason::InvalidRequest);
        auto& budget=found->second;
        const auto source=registry_.accountFor(command.actor_id).id;
        for(const auto& r:budget.requests) {
            Money paid(std::min({r.amount.value(),budget.limit.subtract(budget.spent).value(),candidate->balance(source).value()}));
            if(!registry_.actor(r.recipient).active)paid=Money(0);
            if(r.kind==SpendingKind::PublicWage) {
                const bool labor_ready=candidate->labor_day==command.time.day && candidate->labor_initialized && !candidate->labor_closed;
                if(!(paid==r.amount) || !labor_ready || !candidate->capacityLeft(r.recipient).value())paid=Money(0);
                if(paid.value()) {
                    try {allocateSlot(command.actor_id,r.recipient,Quantity(1),paid);payIncome(command.actor_id,r.recipient,paid,IncomeKind::Wage);}
                    catch(const std::overflow_error&) {return reject(SettlementReason::AmountOverflow);}
                }
            } else if(paid.value()) {
                const auto destination=registry_.accountFor(r.recipient).id;
                candidate->cash.insert_or_assign(source,candidate->balance(source).subtract(paid));probe(SettlementStage::AfterDebit);
                candidate->cash.insert_or_assign(destination,candidate->balance(destination).add(paid));probe(SettlementStage::AfterCredit);
            }
            budget.spent=budget.spent.add(paid);
            candidate->spending_history.push_back({command.command_id,command.time,r.recipient,r.kind,r.amount,paid,r.amount.subtract(paid)});
        }
        budget.executed=true;total=budget.spent;
    } else if constexpr(std::is_same_v<Command,LaborDayCommand>) {
        if(command.time.day<candidate->labor_day)return reject(SettlementReason::InvalidTime);
        const auto expire = [&]() {
            for (const auto& day : candidate->labor_slots.pages()) {
                const auto slots = day.second;
                for (const auto& row : *slots) {
                    if (row.second.remaining.value()) {
                        auto& slot = candidate->labor_slots.edit(row.first);
                        candidate->labor_history.push_back({command.command_id,command.time,LaborEntryKind::Expired,
                            slot.worker,slot.employer,slot.remaining,Money(0)});
                        slot.expired=slot.expired.add(slot.remaining);slot.remaining=Quantity(0);
                    }
                }
            }
        };
        switch(command.action) {
        case LaborDayAction::Advance:
            if(command.time.phase!=1)return reject(SettlementReason::InvalidRequest);
            candidate->government_opening_cash.emplace(command.time.day,candidate->balance(registry_.accountFor(command.actor_id).id));
            if(!command.capacities.empty())return reject(SettlementReason::InvalidRequest);
            if(command.time.day>candidate->labor_day) {
                expire();candidate->labor_day=command.time.day;candidate->labor_initialized=false;candidate->labor_closed=false;
            }
            break;
        case LaborDayAction::SetCapacity:
            if(command.time.day!=candidate->labor_day || candidate->labor_closed)return reject(SettlementReason::LaborDayClosed);
            for(const auto& row:command.capacities) {
                try {
                    if(registry_.actor(row.first).kind!=ActorKind::Person || !registry_.actor(row.first).active)
                        return reject(SettlementReason::Unauthorized);
                } catch(const std::out_of_range&) {return reject(SettlementReason::InvalidReference);}
            }
            if(candidate->labor_initialized) {
                std::map<ActorId,Quantity> original;
                for (const auto& row : candidate->capacities.page(command.time.day)) {
                    original.emplace(row.first.second, row.second);
                }
                if(original!=command.capacities)return reject(SettlementReason::InvalidRequest);
            } else {
                for(const auto& row:command.capacities)candidate->capacities.emplace(std::make_pair(command.time.day,row.first),row.second);
                candidate->labor_initialized=true;
            }
            break;
        case LaborDayAction::CompletePublicWork: {
            if (command.time.phase != 2 || !command.capacities.empty()) return reject(SettlementReason::InvalidRequest);
            if (command.time.day != candidate->labor_day || !candidate->labor_initialized || candidate->labor_closed) {
                return reject(SettlementReason::LaborDayClosed);
            }
            const auto units = candidate->laborFor(command.actor_id);
            if (units.value()) {
                const auto reason = consumeLabor(command.actor_id, units);
                if (reason != SettlementReason::None) return reject(reason);
            }
            break;
        }
        case LaborDayAction::Close:
            if(!command.capacities.empty() || command.time.day!=candidate->labor_day)return reject(SettlementReason::InvalidRequest);
            expire();candidate->labor_closed=true;break;
        default:return reject(SettlementReason::InvalidRequest);
        }
        probe(SettlementStage::AfterInput);
    } else if constexpr(std::is_same_v<Command,EmploymentCommand>) {
        if(!command.units.value())return reject(SettlementReason::InvalidRequest);
        if(candidate->labor_day!=command.time.day || !candidate->labor_initialized || candidate->labor_closed)
            return reject(SettlementReason::LaborDayClosed);
        try {
            if(registry_.actor(command.worker).kind!=ActorKind::Person || !registry_.actor(command.worker).active)
                return reject(SettlementReason::Unauthorized);
        } catch(const std::out_of_range&) {return reject(SettlementReason::InvalidReference);}
        const auto& employer=registry_.actor(command.actor_id);
        if(!command.wage.value() && (!employer.owner_person_id || *employer.owner_person_id!=command.worker))
            return reject(SettlementReason::InvalidRequest);
        if(candidate->capacityLeft(command.worker).value()<command.units.value())return reject(SettlementReason::LaborCapacityExceeded);
        if(employer.kind==ActorKind::Government)return reject(SettlementReason::Unauthorized); // public wages only through frozen budget
        const auto source=registry_.accountFor(command.actor_id).id;
        if(candidate->balance(source).value()<command.wage.value())return reject(SettlementReason::InsufficientFunds);
        try {
            allocateSlot(command.actor_id,command.worker,command.units,command.wage);
            if(command.wage.value())payIncome(command.actor_id,command.worker,command.wage,IncomeKind::Wage);
        } catch(const std::overflow_error&) {return reject(SettlementReason::AmountOverflow);}
        total=command.wage;
    } else if constexpr(std::is_same_v<Command,FoodIntentCommand> || std::is_same_v<Command,ProductIntentCommand>) {
        std::optional<ProductId> product;
        if constexpr(std::is_same_v<Command,ProductIntentCommand>) {
            product=command.product;
            if(!goods_setup_.products.count(*product) || (registry_.actor(command.actor_id).kind==ActorKind::Person &&
                goods_setup_.food_units.count(*product))) return reject(SettlementReason::InvalidRequest);
        } else if(goods_setup_.food_units.empty()) return reject(SettlementReason::InvalidRequest);
        const auto key=std::make_tuple(command.time.day,command.actor_id,product);
        const auto previous=candidate->intent_keys.find(key);
        if(previous!=candidate->intent_keys.end()) {
            const auto& intent=candidate->intents.at(previous->second);
            if(!(intent.target_need==command.target_need) || !(intent.initial_budget==command.budget) ||
                !(intent.max_units==command.max_units)) return reject(SettlementReason::IntentLimit);
            intent_id=intent.id;
        } else {
            if(command.budget.value()>candidate->balance(registry_.accountFor(command.actor_id).id).value())
                return reject(SettlementReason::InsufficientFunds);
            Quantity held(0);
            if(product) held=Quantity(std::min(command.target_need.value(),goodsBalance(command.actor_id,*product).value()));
            else for(const auto& food:goods_setup_.food_units) {
                const auto remaining=command.target_need.subtract(held);
                held=held.add(cappedFoodCredit(goodsBalance(command.actor_id,food.first),food.second,remaining));
            }
            if(candidate->next_intent>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                return reject(SettlementReason::AmountOverflow);
            intent_id=IntentId(candidate->next_intent++);
            candidate->intents.emplace(*intent_id,PurchaseIntent{*intent_id,command.actor_id,command.time.day,
                command.target_need,held,command.target_need.subtract(held),command.budget,command.max_units,
                Quantity(0),Quantity(0),Money(0),1,{},{},product});
            candidate->intent_keys.emplace(key,*intent_id);
        }
    } else if constexpr(std::is_same_v<Command,CancelPurchaseOrderCommand>) {
        const auto* found = candidate->orders.find(command.order_id);
        if(!found) return reject(SettlementReason::InvalidReference);
        const auto entry = found->intent_id;
        const auto& active = candidate->intents.at(entry);
        if(active.actor!=command.actor_id) return reject(SettlementReason::Unauthorized);
        if(active.day!=command.time.day) return reject(SettlementReason::ExpiredIntent);
        if(!found->unfilled_quantity.value() || found->state==PurchaseOrderState::Cancelled)
            return reject(SettlementReason::OrderClosed);
        auto& order = candidate->orders.edit(command.order_id);
        auto& intent = candidate->intents.edit(entry);
        order.cancelled_quantity=order.unfilled_quantity;order.planned_quantity=Quantity(0);
        order.state=PurchaseOrderState::Cancelled;
        if(intent.current_plan && *intent.current_plan==order.id) intent.current_plan.reset();
        if(intent.revision==static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return reject(SettlementReason::VersionOverflow);
        ++intent.revision;
        candidate->order_history.push_back({{command.command_id,command.time,intent.id,order.id,
            PurchaseOrderState::Cancelled,intent.revision,order.cancelled_quantity,Money(0)},SettlementReason::None});
        intent_id=intent.id;order_id=order.id;
    } else if constexpr (std::is_same_v<Command, LoanOriginationCommand>) {
        if (command.principal.value() == 0 || command.rate_basis_points < 0 || command.grace_days < 0 || command.borrower == command.actor_id)
            return reject(SettlementReason::InvalidRequest);
        AccountId lender_account = registry_.accountFor(command.actor_id).id;
        std::optional<AccountId> borrower_account;
        try {
            const auto& borrower = registry_.actor(command.borrower);
            if (!borrower.active) return reject(SettlementReason::InactiveActor);
            if (borrower.kind != ActorKind::Person && borrower.kind != ActorKind::Business)
                return reject(SettlementReason::Unauthorized);
            borrower_account = registry_.accountFor(command.borrower).id;
        } catch (const std::out_of_range&) { return reject(SettlementReason::InvalidReference); }
        if (state_->balance(lender_account).value() < command.principal.value())
            return reject(SettlementReason::InsufficientFunds);
        for (const auto& row : state_->loans) {
            const auto& loan = row.second;
            if (loan.borrower == command.borrower && (loan.state == LoanState::WrittenOff ||
                (command.time.day > loan.due_day && (loan.principal.value() || loan.accrued_interest.value()))))
                return reject(SettlementReason::BorrowingRestricted);
        }
        const auto max = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        const auto grace = static_cast<std::uint64_t>(command.grace_days);
        if (grace > max - 30 || command.time.day > max - 30 - grace || candidate->next_loan > max)
            return reject(SettlementReason::AmountOverflow);
        try {
            cumulativeLoanInterest(command.principal, command.rate_basis_points, 30);
            candidate->cash.insert_or_assign(*borrower_account,
                candidate->balance(*borrower_account).add(command.principal));
        } catch (const std::overflow_error&) { return reject(SettlementReason::AmountOverflow); }
        candidate->cash.insert_or_assign(lender_account,candidate->balance(lender_account).subtract(command.principal));
        probe(SettlementStage::AfterDebit);
        loan_id = LoanId(candidate->next_loan++);
        candidate->loans.emplace(*loan_id, LoanRecord{*loan_id, command.actor_id, command.borrower,
            command.principal, command.principal, Money(0),command.rate_basis_points,
            command.time.day,command.time.day+30,command.time.day,LoanState::Active,command.grace_days});
        candidate->loan_history.push_back({command.command_id,command.time,*loan_id,LoanEntryKind::Originated,
            command.principal,Money(0)});
        total = command.principal;
        probe(SettlementStage::AfterCredit);
    } else if constexpr (std::is_same_v<Command, LoanAccrualCommand>) {
        for (auto& row : candidate->loans) {
            auto& loan = row.second;
            if (loan.lender != command.actor_id) continue;
            const auto reason = accrueLoan(loan);
            if (reason != SettlementReason::None) return reject(reason);
        }
        probe(SettlementStage::AfterInput);
    } else if constexpr (std::is_same_v<Command, LoanRepaymentCommand>) {
        std::vector<LoanId> due;
        for (const auto& row : candidate->loans) if (row.second.borrower == command.actor_id &&
            row.second.state != LoanState::Repaid && row.second.state != LoanState::WrittenOff &&
            command.time.day >= row.second.due_day) due.push_back(row.first);
        if (due.empty()) return reject(SettlementReason::LoanNotDue);
        std::sort(due.begin(),due.end(),[&](LoanId a,LoanId b) {
            const auto& lhs=candidate->loans.at(a); const auto& rhs=candidate->loans.at(b);
            return lhs.due_day == rhs.due_day ? a < b : lhs.due_day < rhs.due_day;
        });
        const auto source = registry_.accountFor(command.actor_id).id;
        for (const auto id : due) {
            auto& loan = candidate->loans.at(id);
            const auto reason = accrueLoan(loan);
            if (reason != SettlementReason::None) return reject(reason);
            const auto available = candidate->balance(source);
            const Money interest(std::min(available.value(),loan.accrued_interest.value()));
            const Money principal(std::min(available.subtract(interest).value(),loan.principal.value()));
            const auto paid = interest.add(principal);
            candidate->cash.insert_or_assign(source,available.subtract(paid));
            probe(SettlementStage::AfterDebit);
            const auto destination = registry_.accountFor(loan.lender).id;
            candidate->cash.insert_or_assign(destination,candidate->balance(destination).add(paid));
            probe(SettlementStage::AfterCredit);
            loan.accrued_interest = loan.accrued_interest.subtract(interest);
            loan.principal = loan.principal.subtract(principal);
            loan.interest_repaid = loan.interest_repaid.add(interest);
            loan.principal_repaid = loan.principal_repaid.add(principal);
            total = total.add(paid);
            if (interest.value()) candidate->loan_history.push_back({command.command_id,command.time,id,
                LoanEntryKind::InterestRepaid,Money(0),interest});
            if (principal.value()) candidate->loan_history.push_back({command.command_id,command.time,id,
                LoanEntryKind::PrincipalRepaid,principal,Money(0)});
            if (!loan.principal.value() && !loan.accrued_interest.value()) {
                changeLoanState(loan,LoanState::Repaid);
            } else if (command.time.day >= loan.due_day + static_cast<std::uint64_t>(loan.grace_days)) {
                candidate->loan_history.push_back({command.command_id,command.time,id,LoanEntryKind::WrittenOff,
                    loan.principal,loan.accrued_interest});
                loan.principal_written_off = loan.principal_written_off.add(loan.principal);
                loan.interest_written_off = loan.interest_written_off.add(loan.accrued_interest);
                loan.principal = Money(0); loan.accrued_interest = Money(0);
                changeLoanState(loan,LoanState::WrittenOff);
            }
        }
        probe(SettlementStage::AfterInput);
    } else if constexpr (std::is_same_v<Command, ToolCommand>) {
        const auto it = candidate->tools.find(command.tool_id);
        if (it == candidate->tools.end()) return reject(SettlementReason::InvalidReference);
        auto& tool = it->second;
        if (tool.owner != command.actor_id) return reject(SettlementReason::Unauthorized);
        if (tool.state == ToolState::Disposed) return reject(SettlementReason::ToolUnavailable);
        const auto before = tool;
        switch (command.action) {
        case ToolAction::Equip:
            if (command.wear.value() || tool.state != ToolState::Stored) return reject(SettlementReason::InvalidRequest);
            tool.state = ToolState::Equipped;
            toolEntry(before, tool, ToolEntryKind::Equipped);
            break;
        case ToolAction::Store:
            if (command.wear.value() || tool.state != ToolState::Equipped) return reject(SettlementReason::InvalidRequest);
            tool.state = ToolState::Stored;
            toolEntry(before, tool, ToolEntryKind::Stored);
            break;
        case ToolAction::Wear:
            if (tool.state != ToolState::Equipped || command.wear.value() == 0 ||
                command.wear.value() > tool.remaining_durability.value()) return reject(SettlementReason::InvalidRequest);
            wearTool(tool, command.wear);
            break;
        default: return reject(SettlementReason::InvalidRequest);
        }
        probe(SettlementStage::AfterInput);
    } else if constexpr (std::is_same_v<Command, PlannedProductionCommand>) {
        const bool primary = command.time.phase == 4 && hasPrimaryProduction(command.actor_id);
        const bool processing = command.time.phase == 6 && hasProcessingProduction(command.actor_id);
        if ((!primary && !processing) || !command.batches.value() || command.time.day != state_->labor_day) {
            return reject(SettlementReason::InvalidRequest);
        }
        const auto& rule = primary ? primaryProductionRule(command.actor_id) : processingProductionRule(command.actor_id);
        const auto plan = planDatedProduction(command.actor_id, command.time.day, command.time.phase, command.batches, rule);
        if (plan.recipe != command.recipe) return reject(SettlementReason::InvalidReference);
        if (command.batches.value() > plan.remaining_natural_capacity.value()) return reject(SettlementReason::ProductionLimit);
        if (command.batches.value() > plan.remaining_material_capacity.value()) return reject(SettlementReason::InsufficientGoods);
        if (!(plan.batches == command.batches)) return reject(SettlementReason::InsufficientLabor);
        if (!(plan.labor == command.labor)) return reject(SettlementReason::InvalidRequest);
        std::vector<ToolId> tools;
        for (const auto& entry : plan.tool_wear) tools.push_back(entry.first);
        if (tools != command.tools) return reject(SettlementReason::ToolUnavailable);
        const auto labor_reason = consumeLabor(command.actor_id, plan.labor);
        if (labor_reason != SettlementReason::None) return reject(labor_reason);
        for (const auto& [id, wear] : plan.tool_wear) {
            auto& tool = candidate->tools.at(id);
            if (tool.state == ToolState::Stored) {
                const auto before = tool;
                tool.state = ToolState::Equipped;
                toolEntry(before, tool, ToolEntryKind::Equipped);
            }
            wearTool(tool, wear);
            probe(SettlementStage::AfterInput);
        }
        std::map<ProductId, Quantity> inputs;
        if (processing) {
            for (const auto& [product, quantity] : goods_setup_.recipes.at(rule.recipe).inputs) {
                inputs.emplace(product, quantity.multiply(plan.batches.value()));
            }
        }
        const auto goods_reason = convertGoods(inputs, {{rule.product, plan.output}});
        if (goods_reason != SettlementReason::None) return reject(goods_reason);
    } else if constexpr (std::is_same_v<Command, FoodConsumptionCommand>) {
        if (command.time.phase != 9 || command.portions.empty()) return reject(SettlementReason::InvalidRequest);
        for (const auto& [product, quantity] : command.portions) {
            if (!isFoodProduct(product) || !quantity.value()) return reject(SettlementReason::InvalidRequest);
            if (quantity.value() > goodsBalance(command.actor_id, product).value()) return reject(SettlementReason::InsufficientGoods);
        }
        for (const auto& [product, quantity] : command.portions) {
            const auto owned = goodsBalance(command.actor_id, product);
            candidate->goods.insert_or_assign({command.actor_id, product}, owned.subtract(quantity));
            recordGoods(command.actor_id, product, GoodsEntryKind::Consumption, quantity);
            probe(SettlementStage::AfterInput);
        }
    } else if constexpr (std::is_same_v<Command, GoodsFlowCommand>) {
        if (command.kind == GoodsFlowKind::Production &&
            (hasPrimaryProduction(command.actor_id) || hasProcessingProduction(command.actor_id) ||
             goods_setup_.merchant_units_per_labor.count(command.actor_id))) return reject(SettlementReason::InvalidRequest);
        if (command.quantity.value() == 0) return reject(SettlementReason::InvalidRequest);
        if (!goods_setup_.products.count(command.product_id)) {
            return reject(SettlementReason::InvalidReference);
        }
        switch (command.kind) {
        case GoodsFlowKind::Production:
        case GoodsFlowKind::Consumption:
        case GoodsFlowKind::Disposal:
            if (command.recipient) return reject(SettlementReason::InvalidRequest);
            break;
        case GoodsFlowKind::Transfer:
            if (!command.recipient || *command.recipient == command.actor_id) {
                return reject(SettlementReason::InvalidRequest);
            }
            try {
                if (!registry_.actor(*command.recipient).active) {
                    return reject(SettlementReason::InactiveActor);
                }
                const auto source_kind=registry_.actor(command.actor_id).kind,recipient_kind=registry_.actor(*command.recipient).kind;
                if(source_kind!=recipient_kind || (source_kind!=ActorKind::Business && source_kind!=ActorKind::Person))
                    return reject(SettlementReason::Unauthorized);
            } catch (const std::out_of_range&) {
                return reject(SettlementReason::InvalidReference);
            }
            break;
        default:
            return reject(SettlementReason::InvalidRequest);
        }
        if(command.kind==GoodsFlowKind::Production) {
            const auto reason=consumeLabor(command.actor_id,command.labor_required);
            if(reason!=SettlementReason::None)return reject(reason);
        }
        const auto before = goodsBalance(command.actor_id, command.product_id);
        const auto key = std::make_pair(command.actor_id, command.product_id);
        const bool isTool = goods_setup_.tool_products.count(command.product_id);
        if (isTool) {
            SettlementReason reason = SettlementReason::InvalidRequest;
            if (command.kind == GoodsFlowKind::Production) {
                reason = createTools(command.actor_id, command.product_id, command.quantity);
                recordGoods(command.actor_id, command.product_id, GoodsEntryKind::Production, command.quantity);
            } else if (command.kind == GoodsFlowKind::Transfer) {
                if (before.value() < command.quantity.value()) return reject(SettlementReason::InsufficientGoods);
                reason = transferTools(command.actor_id, *command.recipient, command.product_id, command.quantity, {});
                recordGoods(command.actor_id, command.product_id, GoodsEntryKind::Delivery, command.quantity);
                recordGoods(*command.recipient, command.product_id, GoodsEntryKind::Receipt, command.quantity);
            }
            if (reason != SettlementReason::None) return reject(reason);
            probe(SettlementStage::AfterOutput);
        } else if (command.kind == GoodsFlowKind::Production) {
            try {
                candidate->goods.insert_or_assign(key, before.add(command.quantity));
            } catch (const std::overflow_error&) {
                return reject(SettlementReason::AmountOverflow);
            }
            recordGoods(command.actor_id, command.product_id, GoodsEntryKind::Production, command.quantity);
            probe(SettlementStage::AfterOutput);
        } else {
            if (before.value() < command.quantity.value()) return reject(SettlementReason::InsufficientGoods);
            candidate->goods.insert_or_assign(key, before.subtract(command.quantity));
            const auto kind = command.kind == GoodsFlowKind::Transfer ? GoodsEntryKind::Delivery
                : command.kind == GoodsFlowKind::Consumption ? GoodsEntryKind::Consumption : GoodsEntryKind::Disposal;
            recordGoods(command.actor_id, command.product_id, kind, command.quantity);
            probe(SettlementStage::AfterInput);
            if (command.kind == GoodsFlowKind::Transfer) {
                const auto recipient = *command.recipient;
                try {
                    candidate->goods.insert_or_assign({recipient, command.product_id},
                        goodsBalance(recipient, command.product_id).add(command.quantity));
                } catch (const std::overflow_error&) {
                    return reject(SettlementReason::AmountOverflow);
                }
                recordGoods(recipient, command.product_id, GoodsEntryKind::Receipt, command.quantity);
                probe(SettlementStage::AfterOutput);
            }
        }
    } else if constexpr (std::is_same_v<Command, GoodsProcessingCommand>) {
        if (command.time.phase != 6 || command.batches.value() == 0 || hasProcessingProduction(command.actor_id) ||
            goods_setup_.merchant_units_per_labor.count(command.actor_id)) {
            return reject(SettlementReason::InvalidRequest);
        }
        const auto recipe = goods_setup_.recipes.find(command.recipe_id);
        if (recipe == goods_setup_.recipes.end()) return reject(SettlementReason::InvalidReference);
        Quantity labor(0);
        std::map<ProductId, Quantity> inputs, outputs;
        try {
            labor = recipe->second.labor_per_batch.multiply(command.batches.value());
            for (const auto& line : recipe->second.inputs) {
                inputs.emplace(line.first, line.second.multiply(command.batches.value()));
            }
            for (const auto& line : recipe->second.outputs) {
                outputs.emplace(line.first, line.second.multiply(command.batches.value()));
            }
        } catch (const std::overflow_error&) {
            return reject(SettlementReason::AmountOverflow);
        }
        const auto labor_reason=consumeLabor(command.actor_id,labor);
        if(labor_reason!=SettlementReason::None)return reject(labor_reason);
        const auto goods_reason = convertGoods(inputs, outputs);
        if (goods_reason != SettlementReason::None) return reject(goods_reason);
    } else {
        if (command.goods || command.payments.empty()) return reject(SettlementReason::InvalidRequest);
        for (const auto& payment : command.payments) {
            if (payment.amount.value() == 0 || payment.account_id == command.source_account) {
                return reject(SettlementReason::InvalidRequest);
            }
            try {
                total = total.add(payment.amount);
            } catch (const std::overflow_error&) {
                return reject(SettlementReason::AmountOverflow);
            }
        }
        if (total.value() > state_->balance(command.source_account).value()) {
            return reject(SettlementReason::InsufficientFunds);
        }

        candidate->cash.insert_or_assign(command.source_account,
            candidate->balance(command.source_account).subtract(total));
        probe(SettlementStage::AfterDebit);
        for (const auto& payment : command.payments) {
            bool active = false;
            try {
                const auto& account = registry_.account(payment.account_id);
                active = registry_.actor(account.owner_actor_id).active;
            } catch (const std::out_of_range&) {
                return reject(SettlementReason::InvalidReference);
            }
            if (!active) return reject(SettlementReason::InactiveActor);
            candidate->cash.insert_or_assign(payment.account_id,
                candidate->balance(payment.account_id).add(payment.amount));
            probe(SettlementStage::AfterCredit);
        }
    }
    try {applyAccounting(*candidate,command.command_id,command.time);}
    catch(const std::overflow_error&) {return reject(SettlementReason::AmountOverflow);}
    probe(SettlementStage::AfterAccounting);
    for(const auto& row:candidate->income_tax) {
        const auto expected=splitIncomeTax(Money(0),Money(0),row.second.income,fiscal_setup_.tax_basis_points);
        if(!(expected.cumulative_tax==row.second.tax))throw std::logic_error("cumulative income tax invariant failed");
    }
    for(const auto& row:candidate->government_budgets) {
        const auto& b=row.second;
        if(b.spent.value()>b.limit.value() || b.limit.value()>b.opening_cash.value() || b.limit.value()>b.configured_limit.value())
            throw std::logic_error("government budget invariant failed");
    }
    for (const auto& day : candidate->labor_slots.pages()) {
        for (const auto& row : *day.second) {
            const auto& slot = row.second;
            if (!(slot.granted == slot.remaining.add(slot.consumed).add(slot.expired)))
                throw std::logic_error("labor slot conservation failed");
        }
    }
    for (const auto& row : candidate->loans) {
        const auto& loan = row.second;
        if (!(loan.original_principal == loan.principal.add(loan.principal_repaid).add(loan.principal_written_off)) ||
            !(loan.total_interest_accrued == loan.accrued_interest.add(loan.interest_repaid).add(loan.interest_written_off)))
            throw std::logic_error("loan principal/interest conservation failed");
    }
    if (!(candidate->total() == candidate->initial_total)) {
        throw std::logic_error("settlement violates cash conservation");
    }
    ++candidate->version;
    candidate->last_time.emplace(command.time);
    SettlementResult result{command.command_id, status,
        success_reason, state_->version, candidate->version, total, loan_id, filled_quantity,
        intent_id,order_id};
    if constexpr(std::is_same_v<Command,PurchaseOrderCommand>) {
        candidate->recordOrder(command,result,registry_,goods_setup_);
    } else if(intent_id) result.intent_version=candidate->intents.at(*intent_id).revision;
    return publish(std::move(candidate), result);
}

} // namespace economy
