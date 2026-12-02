#include "decision/decision_observation.h"

#include <set>

namespace economy {
std::string canonicalDecisionHash(const DecisionRequest& request);

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

bool inPhase(unsigned phase, std::initializer_list<unsigned> allowed) {
    return std::find(allowed.begin(), allowed.end(), phase) != allowed.end();
}

const ObservedQuote* observedQuote(const Observation& o, QuoteId id) {
    const auto result = std::find_if(o.quotes.begin(), o.quotes.end(), [&](const auto& row) {
        return row.quote.id == id;
    });
    return result == o.quotes.end() ? nullptr : &*result;
}

class CandidateRules {
public:
    CandidateRules(const ActorRegistry& registry, const SettlementService& ledger,
                   const ActorRecord& actor, GameTime time, const Observation& observation)
        : registry_(registry), ledger_(ledger), actor_(actor), time_(time), o_(observation) {}

    void operator()(const PassAction&) const {}

    void operator()(const CapitalContributionAction& a) const {
        const auto& business = registry_.actor(a.business);
        require(time_.phase == 2 && person() && a.owner == actor_.id && business.active &&
                business.kind == ActorKind::Business && business.owner_person_id == actor_.id &&
                a.amount.value() > 0 && a.amount.value() <= o_.self.cash.value(),
                "capital candidate does not match owner, cash or phase");
    }

    void operator()(const RequestLoanAction& a) const {
        const auto offer = std::find_if(o_.loan_offers.begin(), o_.loan_offers.end(),
                                        [&](const auto& row) { return row.id == a.offer; });
        require(time_.phase == 2 && (person() || business()) && a.borrower == actor_.id &&
                o_.constraints.eligible_for_loan && offer != o_.loan_offers.end() &&
                a.principal.value() > 0 && a.principal.value() <= offer->maximum.value() &&
                validDecisionId(a.purpose), "loan candidate is outside its public offer");
    }

    void operator()(const PostJobAction& a) const {
        require(time_.phase == 3 && business() && a.business == actor_.id && a.labor_per_slot.value() == 1 &&
                a.gross_wage.value() > 0 && a.slots.value() > 0 &&
                a.slots.value() <= o_.self.cash.value() / a.gross_wage.value() &&
                validDecisionId(a.role), "job candidate exceeds payroll or is not actor's posting");
    }

    void operator()(const AcceptJobAction& a) const {
        const auto offer = std::find_if(o_.jobs.begin(), o_.jobs.end(), [&](const auto& row) { return row.id == a.offer; });
        const auto unallocated = o_.self.labor_capacity.subtract(o_.self.labor_allocated);
        require(time_.phase == 3 && person() && actor_.id == a.person && offer != o_.jobs.end() &&
                a.labor.value() > 0 && a.labor.value() <= unallocated.value() && a.labor.value() <= offer->slots.value(),
                "job applicant has no matching available labor and offer");
    }

    void operator()(const SetPurchaseIntentAction& a) const {
        require(inPhase(time_.phase, {5, 7, 8}) && (person() || business()) &&
                a.purpose == o_.objective.purpose && a.existing == o_.objective.intent &&
                a.product == o_.objective.product && (a.product.has_value() || person()) &&
                a.required == o_.objective.required && a.required.value() > 0 &&
                a.budget.value() <= o_.objective.budget.value() && a.budget.value() <= o_.self.cash.value() &&
                (!a.existing || a.budget.value() <= o_.objective.budget.subtract(o_.objective.spent).value()),
                "intent candidate does not match purchases authorized by the observation");
    }

    void operator()(const PlaceOrderAction& a) const {
        const auto quote = observedQuote(o_, a.quote_id);
        const auto conversion = !quote ? std::nullopt : o_.objective.product
            ? (o_.objective.product == quote->quote.product ? std::optional<Quantity>(Quantity(1)) : std::nullopt)
            : ledger_.foodUnitValue(quote->quote.product);
        require(inPhase(time_.phase, {5, 7, 8}) && o_.objective.intent == a.intent_id && quote &&
                std::binary_search(o_.constraints.channels.begin(), o_.constraints.channels.end(), quote->quote.channel) &&
                conversion && a.quantity.value() <= foodQuantityCeiling(o_.objective.remaining, *conversion) &&
                a.quantity.value() > 0 && a.quantity.value() <= o_.constraints.max_quantity.value() &&
                a.quantity.value() <= o_.objective.remaining_units.value() &&
                a.max_amount.value() <= o_.objective.budget.subtract(o_.objective.spent).value() &&
                a.max_amount.value() <= o_.constraints.max_amount.value() &&
                a.max_amount.value() <= o_.self.cash.value(), "order candidate is outside the observed intent or quote");
    }

    void operator()(const ProduceAction& a) const {
        require(inPhase(time_.phase, {4, 6}) && business() && o_.constraints.allowed_recipes.count(a.recipe) &&
                a.batches.value() > 0 && a.batches.value() <= o_.constraints.max_quantity.value() &&
                a.labor.value() > 0 && a.labor.value() <= ledger_.availableLabor(actor_.id).value(),
                "production candidate exceeds observed recipe or labor");
        const bool primary = time_.phase == 4 && ledger_.hasPrimaryProduction(actor_.id);
        const bool processing = time_.phase == 6 && ledger_.hasProcessingProduction(actor_.id);
        if (primary || processing) {
            const auto plan = primary ? ledger_.planPrimaryProduction(actor_.id, time_.day, a.batches) :
                ledger_.planProcessingProduction(actor_.id, time_.day, a.batches);
            std::vector<ToolId> tool_ids;
            for (const auto& entry : plan.tool_wear) tool_ids.push_back(entry.first);
            require(a.recipe == plan.recipe && a.batches == plan.batches && a.labor == plan.labor && a.tools == tool_ids,
                    "production choice differs from authoritative material, tool and labor plan");
            return;
        }
        std::set<ToolId> used;
        for (auto id : a.tools) {
            const auto tool = std::find_if(o_.self.tools.begin(), o_.self.tools.end(),
                                           [&](const auto& value) { return value.id == id; });
            require(tool != o_.self.tools.end() && used.insert(id).second && tool->state == ToolState::Equipped,
                    "production candidate uses an unavailable or foreign tool");
        }
    }

    void operator()(const ConsumeAction& a) const {
        require(time_.phase == 9 && person() && !a.quantities.empty(), "invalid consume candidate");
        for (const auto& [product, quantity] : a.quantities) {
            require(ledger_.isFoodProduct(product) && quantity.value() > 0 &&
                    quantity.value() <= ledger_.goodsBalance(actor_.id, product).value(),
                    "consume candidate exceeds owned food");
        }
    }

    void operator()(const DistributeAction& a) const {
        require(time_.phase == 11 && business() && actor_.owner_person_id == a.owner && a.gross.value() > 0 &&
                a.reserve.value() >= ledger_.workingReserve(actor_.id).value() &&
                a.gross.value() <= std::max<std::int64_t>(0, o_.self.cash.value() - a.reserve.value()) &&
                a.gross.value() <= ledger_.distributionLimit(actor_.id, time_.day).value(),
                "distribution candidate exceeds owner, reserve or realized profit limits");
    }

    void operator()(const SetNextPriceAction& a) const {
        const auto bounds = o_.constraints.price_bounds.find(a.product);
        require(time_.phase == 12 && business() && a.effective_day == time_.day + 1 &&
                a.effective_day <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) &&
                bounds != o_.constraints.price_bounds.end() &&
                a.unit_price.value() >= bounds->second.first.value() && a.unit_price.value() <= bounds->second.second.value() &&
                std::find(o_.constraints.channels.begin(), o_.constraints.channels.end(), a.channel) !=
                    o_.constraints.channels.end(), "next price candidate violates timing or constraints");
    }

    void operator()(const SetOperatingPlanAction& a) const {
        require(time_.phase == 12 && business() && o_.constraints.allowed_recipes.count(a.recipe) &&
                a.target_batches.value() <= o_.constraints.max_quantity.value() &&
                (a.status != OperatingStatus::Idle || a.target_batches.value() == 0),
                "operating candidate exceeds business plan constraints");
    }

private:
    bool person() const noexcept { return actor_.kind == ActorKind::Person; }
    bool business() const noexcept { return actor_.kind == ActorKind::Business; }

    const ActorRegistry& registry_;
    const SettlementService& ledger_;
    const ActorRecord& actor_;
    GameTime time_;
    const Observation& o_;
};

} // namespace

DecisionRequest makeDecisionRequest(const ActorRegistry& registry, const SettlementService& service,
                                    DecisionDraft draft) {
    require(service.usesRegistry(registry), "decision registry does not match settlement");
    const auto& actor = registry.actor(draft.actor);
    const auto controller = actor.kind == ActorKind::Person ? std::optional<ActorId>(actor.id) : actor.owner_person_id;
    const auto checkedController = [&]() -> std::optional<Personality> {
        if (!controller) return {};
        const auto& person = registry.actor(*controller);
        require(person.kind == ActorKind::Person && person.active && person.personality.has_value(),
                "decision controller must be an active person");
        return person.personality;
    };
    require(validDecisionId(draft.run_id) && validDecisionId(draft.decision_id) && validDecisionId(draft.slot) &&
            validHash(draft.versions.config) && validDecisionId(draft.versions.traits) &&
            validDecisionId(draft.versions.candidates) && validDecisionId(draft.versions.policy),
            "decision identity or versions are not canonical");
    require(draft.max_candidates > 0 && draft.max_candidates <= 256 && !draft.candidates.empty() &&
            draft.candidates.size() <= draft.max_candidates && draft.max_serialized_bytes > 0 &&
            draft.max_serialized_bytes <= 1024 * 1024, "invalid finite decision limits");
    if (draft.previous_result) {
        const auto& previous = *draft.previous_result;
        const bool needs_command = previous.status == ReceiptStatus::Applied || previous.status == ReceiptStatus::Partial ||
                                   previous.status == ReceiptStatus::Rejected || previous.status == ReceiptStatus::Unknown;
        require(validDecisionId(previous.decision_id) && validDecisionId(previous.candidate_id) &&
                needs_command == previous.command.has_value() &&
                (previous.status != ReceiptStatus::Unknown || !previous.state_version_after),
                "invalid previous decision receipt");
    }
    const auto version = service.stateVersion();
    auto observation = buildObservation(registry, service, actor.id, draft.time, std::move(draft.parameters));
    const CandidateRules rules(registry, service, actor, draft.time, observation);
    for (const auto& candidate : draft.candidates) std::visit(rules, candidate.action);
    const auto details = std::make_shared<const DecisionDetails>(
        DecisionDetails{std::move(draft.slot), std::move(draft.versions), checkedController(),
                        std::move(observation), std::move(draft.previous_result), draft.max_serialized_bytes});
    const DecisionRequest unsigned_request(draft.run_id, draft.decision_id, std::string(64, '0'), actor.id,
                                           controller, draft.time, version, draft.candidates, details, &service);
    auto result = DecisionRequest(std::move(draft.run_id), std::move(draft.decision_id),
                                  canonicalDecisionHash(unsigned_request), actor.id, controller, draft.time, version,
                                  std::move(draft.candidates), details, &service);
    serializeDecisionRequest(result); // enforce the limit including the transport fields
    return result;
}

} // namespace economy
