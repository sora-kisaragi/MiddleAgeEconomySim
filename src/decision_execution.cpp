#include "decision/decision_execution.h"

namespace economy {
namespace {

bool executable(const DecisionRequest& request, const Action& action, const SettlementService& ledger,
                bool settle_employment) {
    if (std::holds_alternative<AcceptJobAction>(action)) return settle_employment;
    if (std::holds_alternative<ProduceAction>(action)) {
        return (request.time().phase == 4 && ledger.hasPrimaryProduction(request.actorId())) ||
               (request.time().phase == 6 && ledger.hasProcessingProduction(request.actorId()));
    }
    if (std::holds_alternative<PlaceOrderAction>(action) ||
        std::holds_alternative<CapitalContributionAction>(action) ||
        std::holds_alternative<RequestLoanAction>(action) ||
        std::holds_alternative<DistributeAction>(action)) return true;
    if (const auto* intent = std::get_if<SetPurchaseIntentAction>(&action)) return !intent->existing;
    if (std::holds_alternative<ConsumeAction>(action)) return true;
    return false;
}

ReceiptStatus statusFor(SettlementStatus status) {
    switch (status) {
        case SettlementStatus::Succeeded: return ReceiptStatus::Applied;
        case SettlementStatus::PartiallySucceeded: return ReceiptStatus::Partial;
        case SettlementStatus::Rejected: return ReceiptStatus::Rejected;
    }
    throw std::logic_error("unknown settlement result status");
}

SettlementResult settle(const DecisionRequest& request, const Action& action, const ActorRegistry& registry,
                        SettlementService& ledger, CommandId id) {
    const auto& observation = request.details()->observation;
    const auto time = request.time();
    const auto expected = request.stateVersion();
    const auto& hash = request.inputHash();
    const auto actor = request.actorId();
    const auto controller = request.controllerPersonId();

    if (const auto* order = std::get_if<PlaceOrderAction>(&action)) {
        const auto quote = std::find_if(observation.quotes.begin(), observation.quotes.end(),
            [&](const auto& row) { return row.quote.id == order->quote_id; });
        if (quote == observation.quotes.end()) throw std::logic_error("prepared order lost its quote");
        const PreparedOrderCommand command{id, request.runId(), request.decisionId(), actor,
                                           controller, time, expected, hash, *order};
        return CommandGateway::submitOrder(ledger, command, observation.objective.intent_version,
                                           quote->quote.price_version);
    }
    if (const auto* produce = std::get_if<ProduceAction>(&action)) {
        return ledger.execute(PlannedProductionCommand{id, hash, expected, time, actor, controller,
            produce->recipe, produce->batches, produce->labor, produce->tools});
    }
    if (const auto* capital = std::get_if<CapitalContributionAction>(&action)) {
        return ledger.execute(CapitalCommand{id, hash, expected, time, actor, controller,
                                             capital->business, capital->amount});
    }
    if (const auto* request_loan = std::get_if<RequestLoanAction>(&action)) {
        const auto offer = std::find_if(observation.loan_offers.begin(), observation.loan_offers.end(),
                                       [&](const auto& row) { return row.id == request_loan->offer; });
        if (offer == observation.loan_offers.end()) throw std::logic_error("prepared loan lost its terms");
        return ledger.execute(LoanOriginationCommand{id, hash, expected, time, offer->lender, {},
                                                     actor, request_loan->principal, offer->bps, offer->grace_days});
    }
    if (const auto* accept = std::get_if<AcceptJobAction>(&action)) {
        const auto job = std::find_if(observation.jobs.begin(), observation.jobs.end(),
            [&](const ObservedJobOffer& row) { return row.id == accept->offer; });
        if (job == observation.jobs.end()) throw std::logic_error("prepared employment lost its offer");
        const auto& employer = registry.actor(job->employer);
        return ledger.execute(EmploymentCommand{id, hash, expected, time, employer.id, employer.owner_person_id,
            actor, accept->labor, job->gross_wage.multiply(accept->labor.value())});
    }
    if (const auto* intent = std::get_if<SetPurchaseIntentAction>(&action)) {
        const auto limit = observation.constraints.max_quantity;
        if (intent->product) {
            return ledger.execute(ProductIntentCommand{id, hash, expected, time, actor, controller,
                intent->required, intent->budget, limit, *intent->product});
        }
        return ledger.execute(FoodIntentCommand{id, hash, expected, time, actor, controller,
                                               intent->required, intent->budget, limit});
    }
    if (const auto* consume = std::get_if<ConsumeAction>(&action)) {
        if (consume->quantities.size() > 1) {
            return ledger.execute(FoodConsumptionCommand{id, hash, expected, time, actor, controller, consume->quantities});
        }
        const auto& [product, quantity] = *consume->quantities.begin();
        return ledger.execute(GoodsFlowCommand{id, hash, expected, time, actor, controller,
                                               GoodsFlowKind::Consumption, product, quantity, {}});
    }
    if (const auto* distribution = std::get_if<DistributeAction>(&action)) {
        return ledger.execute(IncomePaymentCommand{id, hash, expected, time, actor, controller,
                                                   distribution->owner, distribution->gross});
    }
    throw std::logic_error("decision action requires coordination");
}

} // namespace

DecisionInvocation::DecisionInvocation(DecisionRequest request, const std::string& transport_run)
    : request_(std::move(request)) {
    if (!request_.details() || request_.runId() != transport_run) {
        throw std::invalid_argument("decision invocation requires a canonical request and bound run");
    }
}

void DecisionInvocation::validateAuthority(const ActorRegistry& registry, const SettlementService& settlement,
                                           const std::string& transport_run) const {
    const auto& objective = request_.details()->observation.objective;
    const auto time = request_.time();
    if (received_ || time.day <= settlement.lastCommittedDay() ||
        (settlement.openDay() && settlement.openDay() != time.day) || transport_run != request_.runId() || request_.origin_ != &settlement ||
        !settlement.usesRegistry(registry) || request_.stateVersion() != settlement.stateVersion() ||
        (objective.intent && settlement.intent(*objective.intent).revision != objective.intent_version)) {
        throw std::invalid_argument("invalid, stale or repeated decision transport binding");
    }
    const auto& actor = registry.actor(request_.actorId());
    const auto controller = actor.kind == ActorKind::Person ? std::optional<ActorId>(actor.id) : actor.owner_person_id;
    if (!actor.active || controller != request_.controllerPersonId() ||
        (controller && (!registry.actor(*controller).active || registry.actor(*controller).kind != ActorKind::Person))) {
        throw std::invalid_argument("registered decision controller is no longer authorized");
    }
}

DecisionExecution DecisionInvocation::receive(const ActorRegistry& registry, SettlementService& settlement,
                                               const std::string& transport_run, const DecisionResponse& response,
                                               const std::function<CommandId()>& allocate, bool settle_employment) {
    validateAuthority(registry, settlement, transport_run);
    auto choice = selectCandidate(request_, response, settlement.stateVersion());
    DecisionReceipt receipt{request_.decisionId(), choice.id, ReceiptStatus::Passed, {}, response.reason_code};
    receipt.state_version_before = request_.stateVersion();
    std::optional<SettlementResult> settled;
    const bool commit = executable(request_, choice.action, settlement, settle_employment);
    if (commit && !allocate) throw std::invalid_argument("settlement needs a trusted command ID allocator");
    received_ = true;
    if (commit) {
        const auto id = allocate();
        receipt.command = id;
        try {
            settled = settle(request_, choice.action, registry, settlement, id);
        } catch (const JournalOutcomeUnknown& error) {
            receipt.status = ReceiptStatus::Unknown;
            throw DecisionOutcomeUnknown(std::move(receipt), error.what());
        }
        receipt.status = statusFor(settled->status);
        receipt.state_version_before = settled->version_before;
        receipt.state_version_after = settled->version_after;
        receipt.order = settled->order_id;
        receipt.intent = settled->intent_id;
        if (settled->reason != SettlementReason::None) receipt.settlement_reason = settled->reason;
        if (const auto* order = std::get_if<PlaceOrderAction>(&choice.action)) {
            receipt.intent = order->intent_id;
            receipt.filled_quantity = settled->filled_quantity;
            receipt.remaining_quantity = order->quantity.subtract(settled->filled_quantity);
            receipt.spent_amount = settled->amount;
            receipt.remaining_budget = settlement.intent(order->intent_id).remainingBudget();
        }
    } else if (!std::holds_alternative<PassAction>(choice.action)) {
        receipt.status = ReceiptStatus::Prepared;
    }
    if (!settled) receipt.state_version_after = receipt.state_version_before;
    return {std::move(receipt), std::move(choice), std::move(settled)};
}

DecisionExecution DecisionInvocation::invokeLocal(const IDecisionPolicy& policy, const ActorRegistry& registry,
                                                   SettlementService& settlement,
                                                   const std::function<CommandId()>& allocate) {
    validateAuthority(registry, settlement, request_.runId());
    const auto response = policy.decide(request_);
    return receive(registry, settlement, request_.runId(), response, allocate);
}

} // namespace economy
