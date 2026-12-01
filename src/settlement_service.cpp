#include "core/settlement_service.h"

#include <algorithm>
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

bool sameRequest(const GoodsFlowCommand& lhs, const GoodsFlowCommand& rhs) {
    return lhs.request_hash == rhs.request_hash &&
        lhs.expected_state_version == rhs.expected_state_version && lhs.time == rhs.time &&
        lhs.actor_id == rhs.actor_id && lhs.controller_person_id == rhs.controller_person_id &&
        lhs.kind == rhs.kind && lhs.product_id == rhs.product_id &&
        lhs.quantity == rhs.quantity && lhs.recipient == rhs.recipient;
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

struct SettlementService::State {
    struct Record {
        std::variant<CashTransferCommand, GoodsProcessingCommand, GoodsFlowCommand, ToolCommand, LoanOriginationCommand, LoanAccrualCommand, LoanRepaymentCommand, TradeCommand> command;
        SettlementResult result;
    };
    std::map<AccountId, Money> cash;
    std::map<std::pair<ActorId, ProductId>, Quantity> goods;
    std::map<ActorId, Quantity> labor;
    std::vector<GoodsEntry> goods_history;
    std::map<ToolId, ToolRecord> tools;
    std::vector<ToolEntry> tool_history;
    std::uint64_t next_tool = 1;
    std::map<LoanId, LoanRecord> loans;
    std::vector<LoanEntry> loan_history;
    std::uint64_t next_loan = 1;
    std::map<QuoteId, Quote> quotes;
    std::map<std::tuple<std::uint64_t,ActorId,ProductId,TradeChannel>,QuoteId> quote_keys;
    std::vector<TradeRecord> trades;
    std::uint64_t next_quote = 1, next_trade = 1;
    Money initial_total{0};
    std::uint64_t version = 0;
    std::optional<GameTime> last_time;
    std::map<CommandId, Record> processed;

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

SettlementService::SettlementService(const ActorRegistry& registry,
                                   const std::map<AccountId, Money>& initial_cash,
                                   SettlementFaultProbe fault_probe, GoodsSetup goods)
    : registry_(registry), state_(std::make_unique<State>()),
      fault_probe_(std::move(fault_probe)), goods_setup_(std::move(goods)) {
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
    for (const auto& entry : goods_setup_.labor) {
        if (registry_.actor(entry.first).kind != ActorKind::Business) {
            throw std::invalid_argument("processing labor belongs to a business");
        }
    }
    for (const auto& definition : goods_setup_.tool_products) {
        if (!goods_setup_.products.count(definition.first) || definition.second.durability.value() == 0)
            throw std::invalid_argument("invalid tool definition");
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
    state_->labor = goods_setup_.labor;
}

SettlementService::~SettlementService() = default;

void SettlementService::probe(SettlementStage stage) const {
    if (fault_probe_) fault_probe_(stage);
}

Money SettlementService::balance(AccountId account) const {
    registry_.account(account);
    return state_->balance(account);
}

Money SettlementService::totalCash() const { return state_->total(); }
std::uint64_t SettlementService::stateVersion() const noexcept { return state_->version; }
std::size_t SettlementService::processedCount() const noexcept { return state_->processed.size(); }

std::optional<SettlementResult> SettlementService::result(CommandId id) const {
    const auto it = state_->processed.find(id);
    return it == state_->processed.end() ? std::nullopt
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

Quantity SettlementService::availableLabor(ActorId actor) const {
    registry_.actor(actor);
    const auto it = state_->labor.find(actor);
    return it == state_->labor.end() ? Quantity(0) : it->second;
}

SettlementResult SettlementService::execute(const CashTransferCommand& command) {
    return executeCommand(command);
}

SettlementResult SettlementService::execute(const GoodsProcessingCommand& command) {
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
std::vector<TradeRecord> SettlementService::trades() const { return state_->trades; }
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
    state_.swap(candidate);
    return result;
}
LoanRecord SettlementService::loan(LoanId id) const { return state_->loans.at(id); }
std::vector<LoanRecord> SettlementService::loans() const {
    std::vector<LoanRecord> result;
    for (const auto& row : state_->loans) result.push_back(row.second);
    return result;
}
std::vector<LoanEntry> SettlementService::loanHistory() const { return state_->loan_history; }
ToolRecord SettlementService::tool(ToolId id) const { return state_->tools.at(id); }
std::vector<ToolRecord> SettlementService::tools() const {
    std::vector<ToolRecord> result;
    for (const auto& row : state_->tools) result.push_back(row.second);
    return result;
}
std::vector<ToolEntry> SettlementService::toolHistory() const { return state_->tool_history; }
Money SettlementService::toolBookValue(ActorId actor, ProductId product) const {
    registry_.actor(actor);
    if (!goods_setup_.tool_products.count(product)) throw std::out_of_range("not a tool product");
    Money sum(0);
    for (const auto& row : state_->tools) if (row.second.owner == actor &&
        row.second.product == product && row.second.state != ToolState::Disposed) sum = sum.add(row.second.book_value);
    return sum;
}

std::vector<GoodsEntry> SettlementService::goodsHistory() const {
    return state_->goods_history;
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
    const auto previous = state_->processed.find(command.command_id);
    if (previous != state_->processed.end()) {
        const auto* stored = std::get_if<Command>(&previous->second.command);
        return stored && sameRequest(*stored, command)
            ? previous->second.result : rejected(SettlementReason::IdConflict);
    }

    const auto publish = [&](std::unique_ptr<State> candidate,
                             SettlementResult result) {
        candidate->processed.emplace(command.command_id, State::Record{command, result});
        probe(SettlementStage::BeforePublish);
        // All copying, allocation, arithmetic and diagnostics finish first.
        // Swapping the one owner publishes balances, version and result together.
        state_.swap(candidate);
        return result;
    };
    const auto reject = [&](SettlementReason reason) {
        return publish(std::make_unique<State>(*state_), rejected(reason));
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
            } else if constexpr (std::is_same_v<Command, GoodsProcessingCommand>) {
                if (actor.kind != ActorKind::Business) return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, LoanOriginationCommand> ||
                                 std::is_same_v<Command, LoanAccrualCommand>) {
                if (actor.kind != ActorKind::Lender) return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, LoanRepaymentCommand> ||
                                 std::is_same_v<Command, TradeCommand>) {
                if (actor.kind != ActorKind::Person && actor.kind != ActorKind::Business)
                    return SettlementReason::Unauthorized;
            } else if constexpr (std::is_same_v<Command, GoodsFlowCommand>) {
                if (command.kind == GoodsFlowKind::Production && actor.kind != ActorKind::Business)
                    return SettlementReason::Unauthorized;
            }
            // Closed business metadata and its account are retained so debts can
            // still be settled; closure cannot erase the repayment obligation.
            if (!actor.active && !std::is_same_v<Command, LoanRepaymentCommand>)
                return SettlementReason::InactiveActor;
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
    Quantity filled_quantity(0);
    auto status = SettlementStatus::Succeeded;
    auto candidate = std::make_unique<State>(*state_);
    const auto recordGoods = [&](ActorId actor, ProductId product,
                                 GoodsEntryKind kind, Quantity quantity) {
        candidate->goods_history.push_back({command.command_id, command.time,
                                            actor, product, kind, quantity});
    };
    const auto toolEntry = [&](const ToolRecord& before, const ToolRecord& after, ToolEntryKind kind) {
        candidate->tool_history.push_back({command.command_id, command.time, before.id, kind,
            before.owner, after.owner, before.remaining_durability, after.remaining_durability});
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
    if constexpr (std::is_same_v<Command, TradeCommand>) {
        if (!command.quantity.value()) return reject(SettlementReason::InvalidRequest);
        const auto found=state_->quotes.find(command.quote_id);
        if(found==state_->quotes.end()) return reject(SettlementReason::InvalidReference);
        const auto& quote=found->second;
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
        const auto affordable=std::min(candidate->balance(source).value(),command.max_payment.value())/quote.unit_price.value();
        const auto owned=goodsBalance(quote.seller,quote.product);
        std::int64_t available=owned.value();
        const bool is_tool=goods_setup_.tool_products.count(quote.product);
        if(is_tool) {
            available=0;
            for(const auto& row:candidate->tools) if(row.second.owner==quote.seller && row.second.product==quote.product &&
                row.second.state==ToolState::Stored && row.second.remaining_durability==row.second.initial_durability)
                available=checkedAdd(available,1);
        }
        if (!command.allow_partial) {
            if(affordable<command.quantity.value()) return reject(SettlementReason::InsufficientFunds);
            if(available<command.quantity.value()) return reject(is_tool && owned.value()>=command.quantity.value()
                ? SettlementReason::UsedTool:SettlementReason::InsufficientGoods);
        }
        const auto quantity=std::min({command.quantity.value(),affordable,available});
        if(!quantity) return reject(affordable==0?SettlementReason::InsufficientFunds:
            is_tool && owned.value()?SettlementReason::UsedTool:SettlementReason::InsufficientGoods);
        filled_quantity=Quantity(quantity);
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
            tool.remaining_durability = tool.remaining_durability.subtract(command.wear);
            toolEntry(before, tool, ToolEntryKind::Worn);
            if (tool.remaining_durability.value() == 0) {
                tool.state = ToolState::Disposed;
                tool.book_value = Money(0);
                toolEntry(tool, tool, ToolEntryKind::Broken);
                recordGoods(tool.owner, tool.product, GoodsEntryKind::Disposal, Quantity(1));
            }
            break;
        default: return reject(SettlementReason::InvalidRequest);
        }
        probe(SettlementStage::AfterInput);
    } else if constexpr (std::is_same_v<Command, GoodsFlowCommand>) {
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
            } catch (const std::out_of_range&) {
                return reject(SettlementReason::InvalidReference);
            }
            break;
        default:
            return reject(SettlementReason::InvalidRequest);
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
        if (command.time.phase != 6 || command.batches.value() == 0) {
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
        if (labor.value() > availableLabor(command.actor_id).value()) {
            return reject(SettlementReason::InsufficientLabor);
        }
        candidate->labor.insert_or_assign(command.actor_id,
            availableLabor(command.actor_id).subtract(labor));
        for (const auto& input : inputs) {
            const auto before = goodsBalance(command.actor_id, input.first);
            if (input.second.value() > before.value()) return reject(SettlementReason::InsufficientGoods);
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
                return reject(SettlementReason::AmountOverflow);
            }
            if (goods_setup_.tool_products.count(output.first)) {
                const auto reason = createTools(command.actor_id, output.first, output.second);
                if (reason != SettlementReason::None) return reject(reason);
            } else candidate->goods.insert_or_assign(key, after);
            recordGoods(command.actor_id, output.first, GoodsEntryKind::Production, output.second);
            probe(SettlementStage::AfterOutput);
        }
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
    const SettlementResult result{command.command_id, status,
        SettlementReason::None, state_->version, candidate->version, total, loan_id, filled_quantity};
    return publish(std::move(candidate), result);
}

} // namespace economy
