#pragma once

#include "core/settlement_service.h"

#include <limits>
#include <string_view>
#include <tuple>
#include <type_traits>

#include "settlement_record_pages.h"

namespace economy::journal_wire {

template<class T, class = void>
struct Codec;

class Writer {
public:
    template<class T> void put(const T& value) { Codec<T>::write(*this, value); }

    template<class... T> void fields(const T&... values) { (put(values), ...); }

    void integer(std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i) bytes_.push_back(static_cast<char>((value >> (8 * i)) & 0xffU));
    }

    void raw(std::string_view bytes) { bytes_.append(bytes); }

    const std::string& bytes() const noexcept { return bytes_; }

private:
    std::string bytes_;
};

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}

    template<class T> T get() { return Codec<T>::read(*this); }

    std::string_view raw(std::size_t size) {
        if (size > bytes_.size()) throw std::runtime_error("truncated journal payload");
        const auto value = bytes_.substr(0, size);
        bytes_.remove_prefix(size);
        return value;
    }

    std::uint64_t integer() {
        const auto bytes = raw(8);
        std::uint64_t value = 0;
        for (unsigned i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
        }
        return value;
    }

    std::size_t length() {
        const auto length = integer();
        if (length > bytes_.size()) throw std::runtime_error("journal payload length exceeds frame");
        return static_cast<std::size_t>(length);
    }

    bool empty() const noexcept { return bytes_.empty(); }

    void end() const {
        if (!bytes_.empty()) throw std::runtime_error("unexpected trailing journal payload");
    }

private:
    std::string_view bytes_;
};

template<class T>
struct Codec<T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>>> {
    static void write(Writer& w, T value) { w.integer(static_cast<std::uint64_t>(value)); }

    static T read(Reader& r) {
        const auto value = r.integer();
        constexpr auto max = static_cast<std::uint64_t>(std::numeric_limits<T>::max());
        if (value <= max) return static_cast<T>(value);
        if constexpr (std::is_signed_v<T>) {
            const auto complement = std::numeric_limits<std::uint64_t>::max() - value;
            if (complement <= max) return static_cast<T>(-1 - static_cast<std::int64_t>(complement));
        }
        throw std::runtime_error("journal integer exceeds field range");
    }
};

template<> struct Codec<bool> {
    static void write(Writer& w, bool value) { w.integer(value ? 1 : 0); }
    static bool read(Reader& r) {
        const auto value = r.integer();
        if (value > 1) throw std::runtime_error("invalid journal boolean");
        return value == 1;
    }
};

template<class T> struct Codec<T, std::enable_if_t<std::is_enum_v<T>>> {
    using Value = std::underlying_type_t<T>;
    static void write(Writer& w, T value) { w.put(static_cast<Value>(value)); }
    static T read(Reader& r) { return static_cast<T>(r.get<Value>()); }
};

template<class Tag> struct Codec<Id<Tag>> {
    static void write(Writer& w, Id<Tag> value) { w.put(value.value()); }
    static Id<Tag> read(Reader& r) { return Id<Tag>(r.get<std::uint64_t>()); }
};

template<class Tag> struct Codec<NonnegativeAmount<Tag>> {
    static void write(Writer& w, NonnegativeAmount<Tag> value) { w.put(value.value()); }
    static NonnegativeAmount<Tag> read(Reader& r) { return NonnegativeAmount<Tag>(r.get<std::int64_t>()); }
};

template<> struct Codec<std::string> {
    static void write(Writer& w, const std::string& value) { w.integer(value.size()); w.raw(value); }
    static std::string read(Reader& r) { const auto size = r.length(); return std::string(r.raw(size)); }
};

template<class T> struct Codec<std::optional<T>> {
    static void write(Writer& w, const std::optional<T>& value) {
        w.put(value.has_value());
        if (value) w.put(*value);
    }
    static std::optional<T> read(Reader& r) {
        if (!r.get<bool>()) return {};
        return r.get<T>();
    }
};

template<class A, class B> struct Codec<std::pair<A, B>> {
    static void write(Writer& w, const std::pair<A, B>& pair) { w.fields(pair.first, pair.second); }
    static std::pair<A, B> read(Reader& r) { return {r.get<A>(), r.get<B>()}; }
};

template<class... T> struct Codec<std::tuple<T...>> {
    using Tuple = std::tuple<T...>;
    static void write(Writer& w, const Tuple& values) {
        std::apply([&](const auto&... parts) { w.fields(parts...); }, values);
    }
    static Tuple read(Reader& r) { return Tuple{r.get<T>()...}; }
};

template<class T> struct Codec<std::vector<T>> {
    static void write(Writer& w, const std::vector<T>& values) {
        w.integer(values.size());
        for (const auto& value : values) w.put(value);
    }
    static std::vector<T> read(Reader& r) {
        const auto size = r.length();
        std::vector<T> values;
        for (std::size_t i = 0; i < size; ++i) values.push_back(r.get<T>());
        return values;
    }
};

template<class K, class V> struct Codec<std::map<K, V>> {
    static void write(Writer& w, const std::map<K, V>& values) {
        w.integer(values.size());
        for (const auto& [key, value] : values) w.fields(key, value);
    }
    static std::map<K, V> read(Reader& r) {
        const auto size = r.length();
        std::map<K, V> values;
        for (std::size_t i = 0; i < size; ++i) {
            auto key = r.get<K>();
            auto value = r.get<V>();
            if (!values.emplace(std::move(key), std::move(value)).second) {
                throw std::runtime_error("duplicate journal map key");
            }
        }
        return values;
    }
};

template<class T> struct Codec<std::set<T>> {
    static void write(Writer& w, const std::set<T>& values) {
        w.integer(values.size());
        for (const auto& value : values) w.put(value);
    }
    static std::set<T> read(Reader& r) {
        const auto size = r.length();
        std::set<T> values;
        for (std::size_t i = 0; i < size; ++i) {
            if (!values.insert(r.get<T>()).second) throw std::runtime_error("duplicate journal set item");
        }
        return values;
    }
};

// Field ordering is the on-disk v1 contract. This list also defines decoding,
// so adding a journaled field requires an explicit format change.
#define JOURNAL_SHAPE(Type, ...) \
    inline auto shape(const Type& v) { return std::tie(__VA_ARGS__); }
#define COMMAND_HEADER v.command_id, v.request_hash, v.expected_state_version, v.time, v.actor_id, v.controller_person_id
JOURNAL_SHAPE(GameTime, v.day, v.phase, v.sequence_in_day)
JOURNAL_SHAPE(CashPayment, v.account_id, v.amount)
JOURNAL_SHAPE(PaidGoods, v.seller, v.product, v.quantity)
JOURNAL_SHAPE(SpendingRequest, v.recipient, v.kind, v.amount, v.need)
JOURNAL_SHAPE(CashTransferCommand, COMMAND_HEADER, v.source_account, v.payments, v.goods)
JOURNAL_SHAPE(GoodsProcessingCommand, COMMAND_HEADER, v.recipe_id, v.batches)
JOURNAL_SHAPE(GoodsFlowCommand, COMMAND_HEADER, v.kind, v.product_id, v.quantity, v.recipient, v.labor_required)
JOURNAL_SHAPE(ToolCommand, COMMAND_HEADER, v.tool_id, v.action, v.wear)
JOURNAL_SHAPE(LoanOriginationCommand, COMMAND_HEADER, v.borrower, v.principal, v.rate_basis_points, v.grace_days)
JOURNAL_SHAPE(LoanAccrualCommand, COMMAND_HEADER)
JOURNAL_SHAPE(LoanRepaymentCommand, COMMAND_HEADER)
JOURNAL_SHAPE(TradeCommand, COMMAND_HEADER, v.quote_id, v.price_version, v.quantity, v.max_payment, v.allow_partial)
JOURNAL_SHAPE(FoodIntentCommand, COMMAND_HEADER, v.target_need, v.budget, v.max_units)
JOURNAL_SHAPE(ProductIntentCommand, COMMAND_HEADER, v.target_need, v.budget, v.max_units, v.product)
JOURNAL_SHAPE(PurchaseOrderCommand, COMMAND_HEADER, v.quote_id, v.price_version, v.quantity, v.max_payment,
              v.allow_partial, v.intent_id, v.intent_version)
JOURNAL_SHAPE(CancelPurchaseOrderCommand, COMMAND_HEADER, v.order_id)
JOURNAL_SHAPE(LaborDayCommand, COMMAND_HEADER, v.action, v.capacities)
JOURNAL_SHAPE(EmploymentCommand, COMMAND_HEADER, v.worker, v.units, v.wage)
JOURNAL_SHAPE(IncomePaymentCommand, COMMAND_HEADER, v.recipient, v.gross)
JOURNAL_SHAPE(GovernmentBudgetCommand, COMMAND_HEADER, v.daily_limit, v.requests)
JOURNAL_SHAPE(GovernmentSpendCommand, COMMAND_HEADER)
JOURNAL_SHAPE(CapitalCommand, COMMAND_HEADER, v.business, v.amount, v.action)
JOURNAL_SHAPE(BusinessFinanceCommand, COMMAND_HEADER, v.working_reserve)
JOURNAL_SHAPE(PlannedProductionCommand, COMMAND_HEADER, v.recipe, v.batches, v.labor, v.tools)
JOURNAL_SHAPE(FoodConsumptionCommand, COMMAND_HEADER, v.portions)
#undef COMMAND_HEADER
JOURNAL_SHAPE(SettlementResult, v.command_id, v.status, v.reason, v.version_before, v.version_after, v.amount,
              v.loan_id, v.filled_quantity, v.intent_id, v.order_id, v.intent_version)
JOURNAL_SHAPE(Quote, v.id, v.seller, v.product, v.unit_price, v.day, v.price_version, v.channel, v.store)
JOURNAL_SHAPE(DatedProductionRule, v.recipe, v.product, v.tool_product, v.daily_batches, v.units_per_batch,
              v.labor_per_manual_batch, v.labor_per_assisted_batch, v.wear_per_batch, v.initial_usable_day, v.acquisition_delay)
JOURNAL_SHAPE(ProcessingRecipe, v.inputs, v.outputs, v.labor_per_batch)
JOURNAL_SHAPE(ToolDefinition, v.durability)
JOURNAL_SHAPE(ToolRecord, v.id, v.owner, v.product, v.initial_durability, v.remaining_durability, v.book_value, v.state)
JOURNAL_SHAPE(ToolWearBasis, v.original_cost, v.charged)
JOURNAL_SHAPE(LoanRecord, v.id, v.lender, v.borrower, v.original_principal, v.principal, v.accrued_interest,
              v.rate_basis_points, v.start_day, v.due_day, v.last_accrual_day, v.state, v.grace_days,
              v.total_interest_accrued, v.principal_repaid, v.interest_repaid, v.principal_written_off, v.interest_written_off)
JOURNAL_SHAPE(LaborSlot, v.worker, v.employer, v.day, v.granted, v.remaining, v.consumed, v.expired, v.paid_wage)
JOURNAL_SHAPE(IncomeTaxState, v.income, v.tax)
JOURNAL_SHAPE(GovernmentBudget, v.day, v.opening_cash, v.configured_limit, v.limit, v.spent, v.requests, v.executed)
JOURNAL_SHAPE(GoodsSetup, v.products, v.recipes, v.balances, v.labor, v.tool_products, v.tools,
              v.food_units, v.worker_capacity, v.book_values, v.tool_wear_bases, v.working_reserves)
JOURNAL_SHAPE(TradeRecord, v.id, v.command_id, v.time, v.quote_id, v.buyer, v.seller, v.product,
              v.quantity, v.unit_price, v.amount, v.tool_ids, v.intent_id, v.order_id)
JOURNAL_SHAPE(PurchaseIntent, v.id, v.actor, v.day, v.target_need, v.held_credit, v.required_purchase,
              v.initial_budget, v.max_units, v.fulfilled, v.purchased_units, v.spent, v.revision,
              v.purchases, v.current_plan, v.target_product)
JOURNAL_SHAPE(PurchaseOrder, v.id, v.intent_id, v.quote_id, v.requested_quantity, v.filled_quantity,
              v.unfilled_quantity, v.planned_quantity, v.cancelled_quantity, v.amount, v.state)
JOURNAL_SHAPE(AccountingTotals, v.sales, v.cost_of_sales, v.wages, v.wear, v.inventory_loss,
              v.interest_expense, v.interest_income, v.subsidies, v.forgiven_principal, v.forgiven_interest,
              v.bad_debt_principal, v.bad_debt_interest, v.distributions, v.opening_capital, v.profit,
              v.operating_cash_flow)
JOURNAL_SHAPE(CommittedLifeData, v.capacity_today, v.need, v.consumed, v.fulfilled, v.shortage,
              v.shortage_days, v.fasting_days, v.next_capacity, v.labor_base, v.labor_min)
JOURNAL_SHAPE(CommittedOperationData, v.active, v.reason, v.activity, v.below_target, v.days_in_state,
              v.days_for_reason, v.resumed)
JOURNAL_SHAPE(CommittedEconomyData, v.shortfalls, v.operations, v.below_half_streak,
              v.village_impaired, v.changed_impairment)
JOURNAL_SHAPE(DecisionTrace, v.kind, v.time, v.actor, v.run_id, v.decision_id, v.input_hash,
              v.candidate_id, v.reason, v.outcome, v.command)
JOURNAL_SHAPE(NextQuoteData, v.seller, v.product, v.channel, v.price)
JOURNAL_SHAPE(NextProductionData, v.recipe, v.version, v.target_batches, v.planned_batches,
              v.wages, v.materials, v.tools, v.purchases, v.reserve)
JOURNAL_SHAPE(NextShopData, v.product, v.target_stock, v.labor_slots, v.wage_budget, v.stock_budget, v.reserve)
JOURNAL_SHAPE(CommittedVillageData, v.effective_day, v.prices, v.plans, v.shops)
JOURNAL_SHAPE(CommittedDayData, v.reference_prices, v.next_labor_capacity, v.satisfaction)
JOURNAL_SHAPE(GoodsEntry, v.command_id, v.time, v.actor_id, v.product_id, v.kind, v.quantity)
JOURNAL_SHAPE(ToolEntry, v.command_id, v.time, v.tool_id, v.kind, v.owner_before, v.owner_after,
              v.durability_before, v.durability_after)
JOURNAL_SHAPE(LaborEntry, v.command_id, v.time, v.kind, v.worker, v.employer, v.units, v.wage)
JOURNAL_SHAPE(PurchaseOrderEvent, v.command_id, v.time, v.intent_id, v.order_id, v.state,
              v.revision, v.quantity, v.amount)
JOURNAL_SHAPE(PurchaseOrderHistoryEntry, v.event, v.reason)
JOURNAL_SHAPE(IncomeEntry, v.command_id, v.time, v.kind, v.payer, v.recipient, v.gross, v.net,
              v.tax, v.cumulative_income, v.cumulative_tax)
JOURNAL_SHAPE(SpendingEntry, v.command_id, v.time, v.recipient, v.kind, v.requested, v.paid, v.unmet)
JOURNAL_SHAPE(LoanEntry, v.command_id, v.time, v.loan_id, v.kind, v.principal, v.interest_delta,
              v.state_before, v.state_after)
JOURNAL_SHAPE(CapitalEntry, v.command_id, v.time, v.owner, v.business, v.amount, v.paid_in_capital)
JOURNAL_SHAPE(AccountingEntry, v.command_id, v.time, v.actor, v.kind, v.amount,
              v.profit_delta, v.operating_cash_delta)
JOURNAL_SHAPE(CostEntry, v.command_id, v.time, v.actor, v.product, v.kind, v.quantity, v.cost, v.tool)
#undef JOURNAL_SHAPE

template<class T>
struct Codec<T, std::void_t<decltype(shape(std::declval<const T&>()))>> {
    using Fields = decltype(shape(std::declval<const T&>()));
    static void write(Writer& w, const T& value) { w.put(shape(value)); }

    template<std::size_t... Indices>
    static T readFields(Reader& r, std::index_sequence<Indices...>) {
        return T{r.get<std::decay_t<std::tuple_element_t<Indices, Fields>>>()...};
    }
    static T read(Reader& r) { return readFields(r, std::make_index_sequence<std::tuple_size_v<Fields>>{}); }
};

template<class Tag>
bool sameWireValue(NonnegativeAmount<Tag> left, NonnegativeAmount<Tag> right) {
    return left == right;
}

template<class V>
bool sameWireValue(const V& left, const V& right) {
    if constexpr (std::is_integral_v<V> || std::is_enum_v<V>) {
        return left == right;
    } else if constexpr (std::is_same_v<V, PurchaseIntent> || std::is_same_v<V, PurchaseOrder> ||
                         std::is_same_v<V, ToolRecord> || std::is_same_v<V, ToolWearBasis> ||
                         std::is_same_v<V, LoanRecord> || std::is_same_v<V, LaborSlot> ||
                         std::is_same_v<V, AccountingTotals> || std::is_same_v<V, IncomeTaxState>) {
        // Compare the same fields and order used by the writer, without
        // allocating two encoded copies for every unchanged row.
        return shape(left) == shape(right);
    } else {
        Writer before, after;
        before.put(left);
        after.put(right);
        return before.bytes() == after.bytes();
    }
}

template<class K, class V>
void mapDelta(Writer& w, const std::map<K, V>& before, const std::map<K, V>& after) {
    // Delta rows hold the new value or no value when a key was removed.
    std::vector<std::pair<K, std::optional<V>>> changed;
    std::vector<K> removed;
    auto previous = before.begin();
    const auto compare = before.key_comp();
    for (const auto& [key, value] : after) {
        while (previous != before.end() && compare(previous->first, key)) {
            removed.push_back(previous->first);
            ++previous;
        }
        if (previous == before.end() || compare(key, previous->first)) {
            changed.emplace_back(key, value);
        } else {
            if (!sameWireValue(previous->second, value)) changed.emplace_back(key, value);
            ++previous;
        }
    }
    // Version 1 lists all new and updated rows before its removed rows.
    for (const auto& key : removed) {
        changed.emplace_back(key, std::nullopt);
    }
    for (; previous != before.end(); ++previous) {
        changed.emplace_back(previous->first, std::nullopt);
    }
    w.put(changed);
}

template<class K, class V, class PageIndex>
void mapDelta(Writer& w, const SettlementRecordPages<K, V, PageIndex>& before,
              const SettlementRecordPages<K, V, PageIndex>& after) {
    std::vector<std::pair<K, std::optional<V>>> changed;
    for (const auto& [ordinal, page] : after.pages()) {
        const auto previous = before.pages().find(ordinal);
        if (previous != before.pages().end() && previous->second == page) continue;
        for (const auto& [key, value] : *page) {
            const auto* old = before.find(key);
            if (!old || !sameWireValue(*old, value)) changed.emplace_back(key, value);
        }
    }
    w.put(changed);
}

template<class History>
void appended(Writer& w, const History& before, const History& after) {
    if (after.size() < before.size()) throw std::logic_error("journal history went backwards");
    w.integer(after.size() - before.size());
    for (std::size_t i = before.size(); i < after.size(); ++i) w.put(after[i]);
}

} // namespace economy::journal_wire
