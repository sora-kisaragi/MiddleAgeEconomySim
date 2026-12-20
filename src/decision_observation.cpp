#include "decision/decision_observation.h"

#include <limits>
#include <type_traits>

namespace economy {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

bool legalCounter(std::uint64_t n) {
    return n > 0 && n <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
}

bool hasStore(const ActorRegistry& registry, ActorId actor) {
    try { return registry.store(registry.storeFor(actor)).active; }
    catch (const std::out_of_range&) { return false; }
}

bool canSeeQuote(const ActorRegistry& registry, const ActorRecord& actor, const Quote& quote) {
    if (quote.seller == actor.id) return false;
    if (actor.kind == ActorKind::Person) return quote.channel == TradeChannel::Retail;
    if (actor.kind != ActorKind::Business) return false;
    if (hasStore(registry, actor.id)) return quote.channel == TradeChannel::Wholesale;
    return quote.channel == TradeChannel::ProducerInput;
}

bool isChannel(TradeChannel channel) {
    return channel == TradeChannel::Retail || channel == TradeChannel::Wholesale ||
           channel == TradeChannel::ProducerInput;
}

bool isKnownState(OperatingStatus state) {
    return state == OperatingStatus::Active || state == OperatingStatus::Idle;
}

void validateConstraints(const SettlementService& service, DecisionConstraints& constraints) {
    std::sort(constraints.channels.begin(), constraints.channels.end());
    for (const auto channel : constraints.channels) require(isChannel(channel), "unknown decision trade channel");
    if (std::adjacent_find(constraints.channels.begin(), constraints.channels.end()) != constraints.channels.end()) {
        throw std::invalid_argument("duplicate allowed trade channel");
    }
    for (const auto& [product, bounds] : constraints.price_bounds) {
        require(service.productCatalog().count(product) && bounds.first.value() > 0 &&
                bounds.first.value() <= bounds.second.value(), "invalid product price bounds");
    }
    for (const auto& recipe : constraints.allowed_recipes) require(validDecisionId(recipe), "invalid recipe reference");
}

DecisionHistory buildHistory(const ActorRegistry& registry, const SettlementService& service, const ActorRecord& actor,
                             GameTime time, DecisionHistory input) {
    const bool end_of_day_plan = time.phase == 12 && service.openDay() == time.day;
    const auto last = end_of_day_plan ? time.day : std::min(time.day - 1, service.lastCommittedDay());
    const auto first = last > 7 ? last - 6 : static_cast<std::uint64_t>(last > 0);
    const auto days = first ? last - first + 1 : 0;
    require((input.start_day == 0 && input.end_day == 0 && input.observations == 0 && !input.shortage.value()) ||
            (input.start_day == first && input.end_day == last && input.observations == days && days > 0),
            "history must match the settled observation window");
    input.start_day = first;
    input.end_day = last;
    input.observations = days;
    const auto inWindow = [&](GameTime t) {
        return days && t.day >= first && t.day <= last && t < time;
    };
    input.sales = Money(0);
    input.income = Money(0);
    input.spending = Money(0);
    input.last_employer.reset();
    for (const auto& sale : service.recentTrades(first)) {
        if (!inWindow(sale.time)) continue;
        if (sale.seller == actor.id) input.sales = input.sales.add(sale.amount);
        if (sale.buyer == actor.id) input.spending = input.spending.add(sale.amount);
    }
    for (const auto& income : service.recentIncome(first)) {
        if (!inWindow(income.time)) continue;
        if (income.recipient == actor.id) input.income = input.income.add(income.net);
        if (income.payer == actor.id) input.spending = input.spending.add(income.gross);
    }
    for (const auto& entry : service.recentLabor(time.day - 1)) {
        if (inWindow(entry.time) && entry.time.day == time.day - 1 && entry.worker == actor.id &&
            entry.kind == LaborEntryKind::Allocated && entry.wage.value() &&
            registry.actor(entry.employer).kind == ActorKind::Business) {
            input.last_employer = entry.employer;
        }
    }
    return input;
}

template<class Offer, class Validate>
std::vector<Offer> orderedOffers(std::vector<Offer> public_offers, Validate validate) {
    std::sort(public_offers.begin(), public_offers.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    for (std::size_t i = 0; i < public_offers.size(); ++i) {
        require(i == 0 || public_offers[i - 1].id != public_offers[i].id, "duplicate public offer ID");
        validate(public_offers[i]);
    }
    return public_offers;
}

} // namespace

Observation buildObservation(const ActorRegistry& registry, const SettlementService& service,
                             ActorId id, GameTime time, ObservationParameters parameters) {
    require(service.usesRegistry(registry), "observation registry does not match settlement");
    const auto& actor = registry.actor(id);
    require(actor.active && time.day > 0 && time.sequence_in_day > 0 &&
            time.day > service.lastCommittedDay() && (!service.openDay() || service.openDay() == time.day) &&
            validDecisionId(parameters.purpose) && isKnownState(parameters.operating_status),
            "invalid observed actor, game time or objective");
    Observation result;
    auto& self = result.self;
    self.cash = service.balance(registry.accountFor(id).id);
    self.operating_status = parameters.operating_status;
    for (auto product : service.productCatalog()) {
        self.inventory.push_back({product, service.goodsBalance(id, product), service.inventoryBookValue(id, product)});
    }
    for (const auto& tool : service.tools()) {
        if (tool.owner == id && tool.state != ToolState::Disposed) self.tools.push_back(tool);
    }
    for (const auto& loan : service.loans()) {
        if (loan.borrower == id || loan.lender == id) self.contracts.push_back(loan);
    }
    for (const auto& slot : service.laborSlots()) {
        if (slot.day == time.day && (slot.worker == id || slot.employer == id)) {
            self.labor_allocated = self.labor_allocated.add(slot.granted);
            self.labor_consumed = self.labor_consumed.add(slot.consumed);
        }
    }
    self.labor_capacity = actor.kind == ActorKind::Person ? parameters.life_capacity : self.labor_allocated;
    require(self.labor_allocated.value() <= self.labor_capacity.value(), "labor allocation exceeds observation capacity");

    auto& objective = result.objective;
    objective.purpose = std::move(parameters.purpose);
    objective.product = parameters.target_product;
    objective.intent = parameters.existing_intent;
    if (objective.product) require(service.productCatalog().count(*objective.product), "unknown observed objective product");
    if (objective.intent) {
        const auto intent = service.intent(*objective.intent);
        require(intent.actor == actor.id && intent.day == time.day && intent.target_product == objective.product,
                "observed intent is owned by another actor or day");
        objective.required = intent.target_need;
        objective.secured = intent.target_need.subtract(intent.remainingNeed());
        objective.remaining = intent.remainingNeed();
        objective.purchased_units = intent.purchased_units;
        objective.remaining_units = intent.remainingUnits();
        objective.intent_version = intent.revision;
        objective.budget = intent.initial_budget;
        objective.spent = intent.spent;
    } else {
        require(parameters.budget.value() <= self.cash.value(), "observation budget exceeds cash");
        objective.required = parameters.required;
        objective.remaining = parameters.required;
        objective.budget = parameters.budget;
    }

    for (const auto& quote : service.publicQuotes(time.day)) {
        if (!parameters.excluded_quotes.count(quote.id) && canSeeQuote(registry, actor, quote)) {
            result.quotes.push_back({quote, service.saleableQuantity(quote.seller, quote.product)});
        }
    }
    result.jobs = orderedOffers(std::move(parameters.public_jobs), [&](const auto& job) {
        const auto& employer = registry.actor(job.employer);
        require(employer.kind == ActorKind::Business && employer.active && job.gross_wage.value() > 0 &&
                job.slots.value() > 0 && job.day == time.day && legalCounter(job.version) && validDecisionId(job.role),
                "invalid public job offer");
    });
    result.loan_offers = orderedOffers(std::move(parameters.public_loans), [&](const auto& loan) {
        const auto& lender = registry.actor(loan.lender);
        require(lender.kind == ActorKind::Lender && lender.active && loan.maximum.value() > 0 &&
                loan.bps >= 0 && loan.grace_days >= 0 && loan.day == time.day && legalCounter(loan.version), "invalid public loan offer");
    });
    for (auto& offer : result.loan_offers) {
        const auto available = service.balance(registry.accountFor(offer.lender).id);
        offer.maximum = Money(std::min(offer.maximum.value(), available.value()));
    }
    result.loan_offers.erase(std::remove_if(result.loan_offers.begin(), result.loan_offers.end(),
        [](const ObservedLoanOffer& offer) { return offer.maximum.value() == 0; }), result.loan_offers.end());
    result.history = buildHistory(registry, service, actor, time, parameters.history);
    const auto& projection = parameters.forecast;
    require((projection.source == ForecastSource::InitialConfig && projection.observations == 0) ||
            (projection.source == ForecastSource::CommittedHistory && projection.observations > 0 &&
             projection.observations <= result.history.observations), "invalid decision forecast source");
    result.forecast = projection;
    validateConstraints(service, parameters.constraints);
    result.constraints = std::move(parameters.constraints);
    return result;
}

} // namespace economy
