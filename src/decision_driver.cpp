#include "decision/decision_driver.h"

namespace economy {
namespace {

const char* receiptName(ReceiptStatus status) {
    switch (status) {
        case ReceiptStatus::Passed: return "PASSED";
        case ReceiptStatus::Prepared: return "PREPARED";
        case ReceiptStatus::Applied: return "APPLIED";
        case ReceiptStatus::Partial: return "PARTIAL";
        case ReceiptStatus::Rejected: return "REJECTED";
        case ReceiptStatus::Unknown: throw std::logic_error("unknown settlement has no confirmed receipt");
    }
    throw std::logic_error("unrecognized decision receipt");
}

const char* stopName(SearchStop stop) {
    switch (stop) {
        case SearchStop::Filled: return "FILLED";
        case SearchStop::BudgetExhausted: return "BUDGET_EXHAUSTED";
        case SearchStop::OffersExhausted: return "OFFERS_EXHAUSTED";
        case SearchStop::PolicyPass: return "POLICY_PASS";
        case SearchStop::SearchLimit: return "SEARCH_LIMIT";
        case SearchStop::StaleState: return "STALE_STATE";
        case SearchStop::UnitLimit: return "UNIT_LIMIT";
    }
    throw std::logic_error("unrecognized search result");
}

using QuoteVersion = std::pair<QuoteId, std::uint64_t>;

bool current(const SettlementService& settlement, std::uint64_t version, const ObservedObjective& objective) {
    return settlement.stateVersion() == version &&
        (!objective.intent || settlement.intent(*objective.intent).revision == objective.intent_version);
}


bool matches(const Quote& quote, const ObservationParameters& params, const SettlementService& ledger) {
    const auto& channels = params.constraints.channels;
    return (params.target_product ? quote.product == *params.target_product : ledger.isFoodProduct(quote.product)) &&
        std::find(channels.begin(), channels.end(), quote.channel) != channels.end();
}

} // namespace

DecisionDriver::DecisionDriver(const ActorRegistry& registry, SettlementService& settlement, DriverOptions options,
                               DecisionClock clock, std::function<CommandId()> allocate)
    : registry_(registry), settlement_(settlement), options_(std::move(options)), clock_(std::move(clock)),
      allocate_(std::move(allocate)) {
    if (!validDecisionId(options_.run_id) || !clock_ || !allocate_ || !options_.max_candidates ||
        options_.max_candidates > 256 || !options_.max_serialized_bytes || options_.max_serialized_bytes > 1024 * 1024) {
        throw std::invalid_argument("invalid decision driver configuration");
    }
}

void DecisionDriver::beginDay(std::uint64_t day) {
    if (stopped_ || settlement_.hasUnresolvedDecision() || settlement_.openDay() != day || day <= day_) {
        throw std::logic_error("driver needs a new open settlement day");
    }
    day_ = day;
    phase_ = 0;
    last_sequence_ = 0;
    actors_.clear();
    phase_actors_.clear();
    slots_.clear();
    searches_.clear();
}

const std::vector<ActorId>& DecisionDriver::enterPhase(unsigned phase, std::vector<ActorId> actors) {
    if (stopped_ || !day_ || settlement_.openDay() != day_ || phase <= 1 || phase > 12 || phase == 10 ||
        phase < phase_ || (phase == phase_ && phase != 2 && phase != 3 && phase != 12)) {
        throw std::logic_error("invalid phase for actor decisions");
    }
    auto used = phase == 3 && phase == phase_ ? phase_actors_ : std::set<ActorId>{};
    for (const auto actor : actors) {
        const auto& row = registry_.actor(actor);
        if (!row.active || (row.kind != ActorKind::Person && row.kind != ActorKind::Business) ||
            !used.insert(actor).second) {
            throw std::invalid_argument("inactive, ineligible or repeated decision actor");
        }
    }
    std::sort(actors.begin(), actors.end());
    if (!actors.empty()) std::rotate(actors.begin(), actors.begin() + (day_ - 1) % actors.size(), actors.end());
    const bool reverse_people = (phase == 3 && reverse_job_seekers_) ||
                                (phase == 8 && reverse_household_buyers_);
    const bool reverse_businesses = phase == 5 && reverse_input_buyers_;
    if ((reverse_people || reverse_businesses) && std::all_of(actors.begin(), actors.end(), [&](ActorId actor) {
            return registry_.actor(actor).kind == (reverse_businesses ? ActorKind::Business : ActorKind::Person);
        })) {
        std::reverse(actors.begin(), actors.end());
    }
    phase_ = phase;
    actors_ = std::move(actors);
    phase_actors_.swap(used);
    slots_.clear();
    actor_index_ = 0;
    return actors_;
}

void DecisionDriver::enterSlot(ActorId actor, const std::string& slot) {
    if (stopped_ || settlement_.hasUnresolvedDecision() || settlement_.openDay() != day_ || !validDecisionId(slot)) {
        throw std::logic_error("driver has no open decision slot");
    }
    const auto position = std::find(actors_.begin() + actor_index_, actors_.end(), actor);
    if (position == actors_.end() || !slots_.emplace(actor, slot).second) {
        throw std::invalid_argument("unexpected actor order or duplicate slot");
    }
    actor_index_ = static_cast<std::size_t>(position - actors_.begin());
}

GameTime DecisionDriver::nextTime() {
    const auto time = clock_(day_, phase_);
    if (time.day != day_ || time.phase != phase_ || time.sequence_in_day <= last_sequence_) {
        throw std::logic_error("decision clock returned invalid or unordered time");
    }
    last_sequence_ = time.sequence_in_day;
    return time;
}

std::string DecisionDriver::idFor(ActorId actor, const std::string& slot, GameTime time) const {
    return "d" + std::to_string(day_) + ".p" + std::to_string(phase_) + ".a" + std::to_string(actor.value()) +
        ".s" + std::to_string(time.sequence_in_day) + "." + slot;
}

void DecisionDriver::record(DecisionTrace trace) {
    try {
        settlement_.recordDecisionTrace(std::move(trace));
    } catch (...) {
        stopped_ = true;
        throw;
    }
}

std::optional<DecisionExecution> DecisionDriver::invoke(ActorId actor, const std::string& slot,
    const ObservationParameters& parameters, const DecisionCandidates& candidates, const IDecisionPolicy& policy,
    const std::optional<DecisionReceipt>& previous, std::optional<GameTime> initial_time,
    const std::function<bool()>& refresh_allowed) try {
    for (int revision = 0; revision < 2; ++revision) {
        if (revision && refresh_allowed && !refresh_allowed()) return std::nullopt;
        const auto time = revision == 0 && initial_time ? *initial_time : nextTime();
        const auto observed_version = settlement_.stateVersion();
        const auto observed = buildObservation(registry_, settlement_, actor, time, parameters);
        auto choices = candidates(observed);
        if (!current(settlement_, observed_version, observed.objective)) continue;
        auto request = makeDecisionRequest(registry_, settlement_,
            {options_.run_id, idFor(actor, slot, time), actor, time, slot, options_.versions, parameters,
             std::move(choices), previous, options_.max_candidates, options_.max_serialized_bytes});
        const auto response = policy.decide(request);
        selectCandidate(request, response, request.stateVersion());
        if (!current(settlement_, request.stateVersion(), request.details()->observation.objective)) continue;

        return settleChoice(request, response);
    }
    return std::nullopt;
} catch (...) {
    stopped_ = true;
    throw;
}

DecisionExecution DecisionDriver::settleChoice(const DecisionRequest& request, const DecisionResponse& response) {
    DecisionInvocation invocation(request, options_.run_id);
    invocation.validateAuthority(registry_, settlement_, options_.run_id);
    const auto candidate = selectCandidate(request, response, settlement_.stateVersion());
    DecisionTrace trace{DecisionTraceKind::Choice, request.time(), request.actorId(), options_.run_id,
                        request.decisionId(), request.inputHash(), candidate.id,
                        decisionReasonName(response.reason_code), "SELECTED", {}};
    record(trace);
    auto result = invocation.receive(registry_, settlement_, options_.run_id, response, allocate_, true);
    trace.kind = DecisionTraceKind::Result;
    trace.command = result.receipt.command;
    trace.outcome = receiptName(result.receipt.status);
    record(std::move(trace));
    return result;
}

DecisionExecution DecisionDriver::submit(const DecisionRequest& request, const IDecisionPolicy& policy) try {
    enterSlot(request.actorId(), request.decisionId());
    const auto time = request.time();
    if (time.day != day_ || time.phase != phase_ || time.sequence_in_day <= last_sequence_ ||
        request.candidates().size() > options_.max_candidates ||
        serializeDecisionRequest(request).size() > options_.max_serialized_bytes) {
        throw std::invalid_argument("stage request does not match the decision driver");
    }
    last_sequence_ = time.sequence_in_day;
    DecisionInvocation(request, options_.run_id).validateAuthority(registry_, settlement_, options_.run_id);
    return settleChoice(request, policy.decide(request));
} catch (...) {
    stopped_ = true;
    throw;
}

std::optional<DecisionExecution> DecisionDriver::decide(ActorId actor, const std::string& slot,
    ObservationParameters parameters, const DecisionCandidates& candidates, const IDecisionPolicy& policy) {
    enterSlot(actor, slot);
    return invoke(actor, slot, parameters, candidates, policy, {});
}

PurchaseSearchResult DecisionDriver::search(ActorId actor, const std::string& slot,
    ObservationParameters parameters, const DecisionCandidates& candidates, const IDecisionPolicy& policy,
    std::optional<std::size_t> max_attempts) {
    enterSlot(actor, slot);
    if (!parameters.existing_intent) throw std::invalid_argument("purchase search requires an existing intent");
    const auto intent_id = *parameters.existing_intent;
    const auto first_time = nextTime();
    const auto initial = buildObservation(registry_, settlement_, actor, first_time, parameters);
    auto scope = searches_.find(intent_id);
    if (scope == searches_.end()) {
        SearchScope opening{{}, 0};
        for (const auto& row : initial.quotes) {
            if (matches(row.quote, parameters, settlement_)) opening.offers.emplace(row.quote.id, row.quote);
        }
        opening.limit = opening.offers.size();
        scope = searches_.emplace(intent_id, std::move(opening)).first;
    }
    auto& opening = scope->second;
    if (max_attempts) opening.limit = std::min(opening.limit, *max_attempts);
    std::set<QuoteVersion> attempted;
    std::set<CommandId> earlier_orders;
    const auto syncAttempts = [&] {
        for (const auto& row : settlement_.orderHistory()) {
            const auto& event = row.event;
            if (event.intent_id != intent_id || event.time.day != day_ ||
                (event.state != PurchaseOrderState::Filled && event.state != PurchaseOrderState::PartiallyFilled &&
                 event.state != PurchaseOrderState::Rejected)) continue;
            const auto quote_id = settlement_.order(event.order_id).quote_id;
            const auto found = opening.offers.find(quote_id);
            if (found == opening.offers.end()) continue;
            if (event.state == PurchaseOrderState::Rejected && row.reason != SettlementReason::InsufficientGoods &&
                row.reason != SettlementReason::InsufficientFunds && row.reason != SettlementReason::InsufficientLabor &&
                row.reason != SettlementReason::UsedTool &&
                row.reason != SettlementReason::HandlingLimit && row.reason != SettlementReason::LaborCapacityExceeded) continue;
            if (!earlier_orders.insert(event.command_id).second) continue;
            attempted.emplace(quote_id, found->second.price_version);
            parameters.excluded_quotes.insert(quote_id);
        }
    };
    std::vector<DecisionExecution> attempts;
    std::optional<DecisionReceipt> previous;
    bool had_order_candidate = false;
    const DecisionCandidates remaining = [&](const Observation& observation) {
        syncAttempts();
        auto available = observation;
        available.quotes.erase(std::remove_if(available.quotes.begin(), available.quotes.end(),
            [&](const ObservedQuote& row) {
                return !opening.offers.count(row.quote.id) || !matches(row.quote, parameters, settlement_) ||
                    attempted.count({row.quote.id, row.quote.price_version});
            }), available.quotes.end());
        had_order_candidate = false;
        if (available.quotes.empty()) return std::vector<Candidate>{{"pass", PassAction{"no-eligible-quote"}}};
        auto choices = candidates(available);
        for (const auto& choice : choices) {
            if (std::holds_alternative<PassAction>(choice.action)) continue;
            const auto* order = std::get_if<PlaceOrderAction>(&choice.action);
            if (!order || order->intent_id != intent_id ||
                std::none_of(available.quotes.begin(), available.quotes.end(),
                    [&](const ObservedQuote& row) { return row.quote.id == order->quote_id; })) {
                throw std::invalid_argument("purchase candidate is outside the remaining intent or quotes");
            }
            had_order_candidate = true;
        }
        return choices;
    };
    const auto finish = [&](SearchStop stop) {
        const auto time = nextTime();
        const auto reason = stopName(stop);
        record({DecisionTraceKind::SearchEnd, time, actor, options_.run_id, idFor(actor, slot, time), {}, {}, reason, reason, {}});
        return PurchaseSearchResult{stop, settlement_.intent(intent_id), std::move(attempts)};
    };
    const auto stoppedBy = [&]() -> std::optional<SearchStop> {
        syncAttempts();
        const auto intent = settlement_.intent(intent_id);
        if (!intent.remainingNeed().value()) return SearchStop::Filled;
        if (!intent.remainingUnits().value()) return SearchStop::UnitLimit;
        bool untried_offer = false;
        bool affordable_offer = false;
        const auto funds = std::min({intent.remainingBudget().value(),
            settlement_.balance(registry_.accountFor(actor).id).value(), parameters.constraints.max_amount.value()});
        for (const auto& [quote_id, quote] : opening.offers) {
            if (attempted.count({quote_id, quote.price_version}) || parameters.excluded_quotes.count(quote_id) ||
                !matches(quote, parameters, settlement_)) continue;
            untried_offer = true;
            affordable_offer |= quote.unit_price.value() <= funds;
        }
        if (!untried_offer) return SearchStop::OffersExhausted;
        if (!affordable_offer) return SearchStop::BudgetExhausted;
        if (earlier_orders.size() >= opening.limit) {
            return SearchStop::SearchLimit;
        }
        return std::nullopt;
    };
    while (true) {
        if (const auto stop = stoppedBy()) return finish(*stop);
        auto result = invoke(actor, slot, parameters, remaining, policy, previous,
            attempts.empty() ? std::optional<GameTime>{first_time} : std::nullopt, [&] { return !stoppedBy(); });
        if (!result) return finish(stoppedBy().value_or(SearchStop::StaleState));
        previous = result->receipt;
        const auto order = std::get_if<PlaceOrderAction>(&result->selected.action);
        if (!order) {
            attempts.push_back(std::move(*result));
            return finish(had_order_candidate ? SearchStop::PolicyPass : SearchStop::OffersExhausted);
        }
        if (!result->settlement) throw std::logic_error("purchase search did not return a settlement");
        const auto quote = settlement_.quote(order->quote_id);
        attempted.emplace(quote.id, quote.price_version);
        parameters.excluded_quotes.insert(quote.id);
        attempts.push_back(std::move(*result));
    }
}

RecordedDecisionPolicy::RecordedDecisionPolicy(std::vector<DecisionTrace> traces) {
    for (auto& trace : traces) {
        if (trace.kind == DecisionTraceKind::Choice) choices_.push_back(std::move(trace));
    }
}

DecisionResponse RecordedDecisionPolicy::decide(const DecisionRequest& request) const {
    if (next_ == choices_.size()) throw std::invalid_argument("recorded choices are exhausted");
    const auto& choice = choices_[next_];
    const auto reason = std::find_if(decision_reason_names.begin(), decision_reason_names.end(),
        [&](const char* name) { return choice.reason == name; });
    if (!(choice.time == request.time()) || choice.actor != request.actorId() || choice.decision_id != request.decisionId() ||
        choice.input_hash != request.inputHash() || reason == decision_reason_names.end()) {
        throw std::invalid_argument("recorded choice no longer matches the decision observation");
    }
    DecisionResponse response{"decision.v1", request.decisionId(), request.inputHash(), choice.candidate_id,
        static_cast<ReasonCode>(reason - decision_reason_names.begin())};
    selectCandidate(request, response, request.stateVersion());
    ++next_;
    return response;
}

} // namespace economy
