#include "decision/decision_observation.h"
#include "strict_json.h"

#include <iomanip>
#include <locale>
#include <sstream>

namespace economy {
namespace {

std::string jsonQuoted(std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char byte : value) {
        if (byte == '"' || byte == '\\') {
            result.push_back('\\');
            result.push_back(static_cast<char>(byte));
        } else if (byte < 0x20) {
            result += "\\u00";
            result.push_back(hex[byte >> 4]);
            result.push_back(hex[byte & 15]);
        } else {
            result.push_back(static_cast<char>(byte));
        }
    }
    result.push_back('"');
    // The parser checks UTF-8 scalar values without normalizing them.
    strict_json::parse(result, result.size()).text();
    return result;
}

using Fields = std::map<std::string, std::string>;

std::string object(const Fields& fields) {
    std::string result = "{";
    for (const auto& [key, value] : fields) {
        if (result.size() > 1) result += ',';
        result += jsonQuoted(key) + ':' + value;
    }
    return result + '}';
}

template<class Value>
std::string number(Value value) { return jsonQuoted(std::to_string(value)); }

template<class Tag>
std::string number(Id<Tag> value) { return number(value.value()); }

template<class Tag>
std::string number(NonnegativeAmount<Tag> value) { return number(value.value()); }

template<class Value>
std::string number(const std::optional<Value>& value) { return value ? number(*value) : "null"; }

const char* boolean(bool flag) { return flag ? "true" : "false"; }

template<class Range, class Encode>
std::string array(const Range& values, Encode encode) {
    std::string result = "[";
    for (const auto& value : values) {
        if (result.size() > 1) result += ',';
        result += encode(value);
    }
    return result + ']';
}

const char* channel(TradeChannel value) {
    switch (value) {
        case TradeChannel::Retail: return "RETAIL";
        case TradeChannel::Wholesale: return "WHOLESALE";
        case TradeChannel::ProducerInput: return "PRODUCER_INPUT";
    }
    throw std::invalid_argument("unknown trade channel");
}

const char* operating(OperatingStatus value) {
    switch (value) {
        case OperatingStatus::Active: return "ACTIVE";
        case OperatingStatus::Idle: return "IDLE";
    }
    throw std::invalid_argument("unknown operating status");
}

const char* operatingReason(OperatingReason value) {
    switch (value) {
        case OperatingReason::Plan: return "PLAN";
        case OperatingReason::Demand: return "DEMAND";
        case OperatingReason::Cash: return "CASH";
        case OperatingReason::Materials: return "MATERIALS";
        case OperatingReason::Labor: return "LABOR";
        case OperatingReason::Capacity: return "CAPACITY";
        case OperatingReason::Stock: return "STOCK";
    }
    throw std::invalid_argument("unknown operating reason");
}

const char* receiptStatus(ReceiptStatus value) {
    switch (value) {
        case ReceiptStatus::Passed: return "PASSED";
        case ReceiptStatus::Prepared: return "PREPARED";
        case ReceiptStatus::Applied: return "APPLIED";
        case ReceiptStatus::Partial: return "PARTIAL";
        case ReceiptStatus::Rejected: return "REJECTED";
        case ReceiptStatus::Unknown: return "UNKNOWN";
    }
    throw std::invalid_argument("unknown previous result status");
}

const char* settlementReason(SettlementReason reason) {
    switch (reason) {
        case SettlementReason::None: return "NONE";
        case SettlementReason::IdConflict: return "ID_CONFLICT";
        case SettlementReason::InvalidRequest: return "INVALID_REQUEST";
        case SettlementReason::InvalidTime: return "INVALID_TIME";
        case SettlementReason::StaleState: return "STALE_STATE";
        case SettlementReason::InvalidReference: return "INVALID_REFERENCE";
        case SettlementReason::Unauthorized: return "UNAUTHORIZED";
        case SettlementReason::InactiveActor: return "INACTIVE_ACTOR";
        case SettlementReason::InsufficientFunds: return "INSUFFICIENT_FUNDS";
        case SettlementReason::AmountOverflow: return "AMOUNT_OVERFLOW";
        case SettlementReason::VersionOverflow: return "VERSION_OVERFLOW";
        case SettlementReason::InsufficientGoods: return "OUT_OF_STOCK";
        case SettlementReason::InsufficientLabor: return "INSUFFICIENT_LABOR";
        case SettlementReason::ToolUnavailable: return "TOOL_UNAVAILABLE";
        case SettlementReason::UsedTool: return "USED_TOOL";
        case SettlementReason::LoanNotDue: return "LOAN_NOT_DUE";
        case SettlementReason::BorrowingRestricted: return "BORROWING_INELIGIBLE";
        case SettlementReason::ExpiredQuote: return "EXPIRED_QUOTE";
        case SettlementReason::StaleQuote: return "STALE_QUOTE";
        case SettlementReason::SelfTrade: return "SELF_TRADE";
        case SettlementReason::TradeFlowNotAllowed: return "TRADE_FLOW_NOT_ALLOWED";
        case SettlementReason::IntentLimit: return "INTENT_LIMIT";
        case SettlementReason::StaleIntent: return "STALE_INTENT";
        case SettlementReason::ExpiredIntent: return "EXPIRED_INTENT";
        case SettlementReason::IntentRequired: return "INTENT_REQUIRED";
        case SettlementReason::OrderClosed: return "ORDER_CLOSED";
        case SettlementReason::LaborCapacityExceeded: return "LABOR_CAPACITY_EXCEEDED";
        case SettlementReason::LaborDayClosed: return "LABOR_DAY_CLOSED";
        case SettlementReason::CapitalReturnDisabled: return "CAPITAL_RETURN_DISABLED";
        case SettlementReason::DistributionLimit: return "DISTRIBUTION_LIMIT";
        case SettlementReason::OutstandingDueDebt: return "OUTSTANDING_DUE_DEBT";
        case SettlementReason::DistributionAlreadyDone: return "DISTRIBUTION_ALREADY_DONE";
        case SettlementReason::ProductionLimit: return "PRODUCTION_LIMIT";
        case SettlementReason::HandlingLimit: return "HANDLING_LIMIT";
    }
    throw std::invalid_argument("unknown previous settlement reason");
}

using EncodedAction = std::pair<const char*, Fields>;

EncodedAction encode(const PassAction& a) {
    return {"PASS", {{"reason", jsonQuoted(a.reason)}}};
}
EncodedAction encode(const CapitalContributionAction& a) {
    return {"CAPITAL_CONTRIBUTION", {{"owner_person_id", number(a.owner)}, {"business_id", number(a.business)},
                                     {"amount", number(a.amount)}}};
}
EncodedAction encode(const RequestLoanAction& a) {
    return {"REQUEST_LOAN", {{"loan_offer_id", number(a.offer)}, {"borrower_id", number(a.borrower)},
                             {"principal", number(a.principal)}, {"purpose", jsonQuoted(a.purpose)}}};
}
EncodedAction encode(const PostJobAction& a) {
    return {"POST_JOB", {{"business_id", number(a.business)}, {"gross_wage_per_slot", number(a.gross_wage)},
                         {"labor_per_slot", number(a.labor_per_slot)}, {"slots", number(a.slots)}, {"role", jsonQuoted(a.role)}}};
}
EncodedAction encode(const AcceptJobAction& a) {
    return {"ACCEPT_JOB", {{"job_offer_id", number(a.offer)}, {"person_id", number(a.person)},
                           {"labor_quantity", number(a.labor)}}};
}
EncodedAction encode(const SetPurchaseIntentAction& a) {
    return {"SET_PURCHASE_INTENT", {{"purpose", jsonQuoted(a.purpose)}, {"intent_id", number(a.existing)},
                                     {"product_id", number(a.product)}, {"required", number(a.required)},
                                     {"budget", number(a.budget)}}};
}
EncodedAction encode(const PlaceOrderAction& a) {
    return {"PLACE_ORDER", {{"intent_id", number(a.intent_id)}, {"quote_id", number(a.quote_id)},
                        {"quantity", number(a.quantity)}, {"max_amount", number(a.max_amount)},
                        {"allow_partial", boolean(a.allow_partial)}}};
}
EncodedAction encode(const ProduceAction& a) {
    return {"PRODUCE", {{"recipe_id", jsonQuoted(a.recipe)}, {"batch_count", number(a.batches)},
                         {"labor_quantity", number(a.labor)}, {"tool_ids", array(a.tools, [](ToolId id) { return number(id); })}}};
}
EncodedAction encode(const ConsumeAction& a) {
    return {"CONSUME", {{"items", array(a.quantities, [](const auto& row) {
        return object({{"product_id", number(row.first)}, {"quantity", number(row.second)}});
    })}}};
}
EncodedAction encode(const DistributeAction& a) {
    return {"DISTRIBUTE", {{"owner_person_id", number(a.owner)}, {"gross_amount", number(a.gross)},
                           {"next_day_reserve", number(a.reserve)}}};
}
EncodedAction encode(const SetNextPriceAction& a) {
    return {"SET_NEXT_PRICE", {{"product_id", number(a.product)}, {"channel", jsonQuoted(channel(a.channel))},
                               {"unit_price", number(a.unit_price)}, {"effective_day", number(a.effective_day)}}};
}
EncodedAction encode(const SetOperatingPlanAction& a) {
    return {"SET_OPERATING_PLAN", {{"recipe_id", jsonQuoted(a.recipe)}, {"target_batches", number(a.target_batches)},
                                    {"status", jsonQuoted(operating(a.status))}, {"reason", jsonQuoted(operatingReason(a.reason))}}};
}

std::string encodeFeature(SignedInteger value) { return number(value.value()); }
std::string encodeFeature(const IntegerRatio& value) {
    if (value.denominator.value() == 0) throw std::invalid_argument("feature denominator is zero");
    return object({{"numerator", number(value.numerator.value())}, {"denominator", number(value.denominator)}});
}
std::string encodeFeature(const std::string& value) { return jsonQuoted(value); }

std::string candidate(const Candidate& row) {
    auto [kind, args] = std::visit([](const auto& action) { return encode(action); }, row.action);
    Fields features;
    for (const auto& [name, value] : row.features) {
        const auto ascii = [](unsigned char c) {
            return c == '_' || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        };
        if (name.empty() || name.size() > 64 || !std::all_of(name.begin(), name.end(), ascii)) {
            throw std::invalid_argument("invalid feature name");
        }
        features.emplace(name, std::visit([](const auto& feature) { return encodeFeature(feature); }, value));
    }
    return object({{"id", jsonQuoted(row.id)}, {"kind", jsonQuoted(kind)}, {"args", object(args)}, {"features", object(features)}});
}

std::string encodeSelf(const ObservedSelf& self) {
    return object({{"cash", number(self.cash)}, {"operating_status", jsonQuoted(operating(self.operating_status))},
        {"inventory", array(self.inventory, [](const auto& row) {
            return object({{"product_id", number(row.product)}, {"quantity", number(row.quantity)},
                           {"book_value", number(row.book_value)}});
        })},
        {"tools", array(self.tools, [](const auto& row) {
            return object({{"tool_id", number(row.id)}, {"product_id", number(row.product)},
                           {"remaining_durability", number(row.remaining_durability)},
                           {"book_value", number(row.book_value)}, {"state", number(static_cast<int>(row.state))}});
        })},
        {"contracts", array(self.contracts, [](const auto& row) {
            return object({{"loan_id", number(row.id)}, {"lender_id", number(row.lender)}, {"borrower_id", number(row.borrower)},
                           {"principal", number(row.principal)}, {"interest", number(row.accrued_interest)},
                           {"due_day", number(row.due_day)}, {"state", number(static_cast<int>(row.state))}});
        })},
        {"labor_capacity", number(self.labor_capacity)}, {"labor_allocated", number(self.labor_allocated)},
        {"labor_consumed", number(self.labor_consumed)}});
}

std::string encodeObjective(const ObservedObjective& objective) {
    return object({{"purpose", jsonQuoted(objective.purpose)}, {"intent_id", number(objective.intent)},
        {"intent_version", number(objective.intent_version)}, {"product_id", number(objective.product)},
        {"required", number(objective.required)}, {"secured", number(objective.secured)},
        {"remaining", number(objective.remaining)}, {"budget", number(objective.budget)},
        {"spent", number(objective.spent)}, {"purchased_units", number(objective.purchased_units)},
        {"remaining_units", number(objective.remaining_units)}});
}

std::string encodeMarket(const Observation& o) {
    return object({{"quotes", array(o.quotes, [](const auto& row) {
        const auto& q = row.quote;
        return object({{"quote_id", number(q.id)}, {"seller_id", number(q.seller)}, {"store_id", number(q.store)},
                       {"product_id", number(q.product)}, {"channel", jsonQuoted(channel(q.channel))},
                       {"unit_price", number(q.unit_price)}, {"day", number(q.day)},
                       {"price_version", number(q.price_version)}, {"available", number(row.available)}});
    })}, {"job_offers", array(o.jobs, [](const auto& job) {
        return object({{"job_offer_id", number(job.id)}, {"employer_id", number(job.employer)},
                       {"gross_wage_per_slot", number(job.gross_wage)}, {"slots", number(job.slots)},
                       {"role", jsonQuoted(job.role)}, {"day", number(job.day)}, {"version", number(job.version)}});
    })}, {"loan_offers", array(o.loan_offers, [](const auto& loan) {
        return object({{"loan_offer_id", number(loan.id)}, {"lender_id", number(loan.lender)},
                       {"principal_max", number(loan.maximum)}, {"bps", number(loan.bps)}, {"grace_days", number(loan.grace_days)},
                       {"day", number(loan.day)}, {"version", number(loan.version)}});
    })}});
}

std::string encodeObservation(const Observation& o) {
    const auto& h = o.history;
    const auto& f = o.forecast;
    const auto& c = o.constraints;
    return object({{"self", encodeSelf(o.self)}, {"objective", encodeObjective(o.objective)}, {"market", encodeMarket(o)},
        {"history", object({{"start_day", number(h.start_day)}, {"end_day", number(h.end_day)},
            {"observation_days", number(h.observations)}, {"sales", number(h.sales)}, {"income", number(h.income)},
            {"spending", number(h.spending)}, {"last_employer_id", number(h.last_employer)}, {"shortage", number(h.shortage)}})},
        {"forecast", object({{"source", jsonQuoted(f.source == ForecastSource::InitialConfig
            ? "initial_config" : "committed_history")}, {"observation_days", number(f.observations)},
            {"demand", number(f.demand)}, {"net_income", number(f.net_income)}, {"expense", number(f.expense)},
            {"repayable", number(f.repayable)}})},
        {"constraints", object({{"max_quantity", number(c.max_quantity)}, {"max_amount", number(c.max_amount)},
            {"eligible_for_loan", boolean(c.eligible_for_loan)},
            {"channels", array(c.channels, [](auto trade) { return jsonQuoted(channel(trade)); })},
            {"allowed_recipes", array(c.allowed_recipes, [](const auto& recipe) { return jsonQuoted(recipe); })},
            {"price_bounds", array(c.price_bounds, [](const auto& row) {
                return object({{"product_id", number(row.first)}, {"minimum", number(row.second.first)},
                               {"maximum", number(row.second.second)}});
            })}})}});
}

std::string canonicalJson(const DecisionRequest& request, bool transport) {
    const auto* details = request.details();
    if (!details) throw std::invalid_argument("decision needs a complete observation");
    const auto& versions = details->versions;
    const auto& time = request.time();
    std::string traits = "null";
    if (details->personality) {
        Fields fields;
        for (std::size_t i = 0; i < traitKeys().size(); ++i) {
            fields.emplace(traitKeys()[i], std::to_string(details->personality->values()[i]));
        }
        traits = object(fields);
    }
    std::string previous = "null";
    if (details->previous_result) {
        const auto& p = *details->previous_result;
        previous = object({{"decision_id", jsonQuoted(p.decision_id)}, {"candidate_id", jsonQuoted(p.candidate_id)},
                           {"status", jsonQuoted(receiptStatus(p.status))}, {"command_id", number(p.command)},
                           {"order_id", number(p.order)}, {"intent_id", number(p.intent)},
                           {"reason_code", jsonQuoted(decisionReasonName(p.reason))},
                           {"settlement_reason", p.settlement_reason ? jsonQuoted(settlementReason(*p.settlement_reason)) : "null"},
                           {"filled_quantity", number(p.filled_quantity)}, {"remaining_quantity", number(p.remaining_quantity)},
                           {"spent_amount", number(p.spent_amount)}, {"remaining_budget", number(p.remaining_budget)},
                           {"state_version_before", number(p.state_version_before)}, {"state_version_after", number(p.state_version_after)}});
    }
    Fields archive{
        {"schema_version", jsonQuoted("decision.v1")}, {"decision_id", jsonQuoted(request.decisionId())},
        {"actor_id", number(request.actorId())}, {"controller_person_id", number(request.controllerPersonId())},
        {"time", object({{"day", number(time.day)}, {"phase", std::to_string(time.phase)}, {"slot", jsonQuoted(details->slot)}})},
        {"versions", object({{"state", number(request.stateVersion())}, {"config", jsonQuoted(versions.config)},
            {"traits", jsonQuoted(versions.traits)}, {"candidates", jsonQuoted(versions.candidates)}, {"policy", jsonQuoted(versions.policy)}})},
        {"personality", std::move(traits)}, {"observation", encodeObservation(details->observation)},
        {"candidates", array(request.candidates(), candidate)}, {"previous_result", std::move(previous)}};
    if (transport) {
        archive.emplace("run_id", jsonQuoted(request.runId()));
        archive.emplace("input_hash", jsonQuoted(request.inputHash()));
    }
    const auto result = object(archive);
    if (result.size() > details->max_serialized_bytes) throw std::invalid_argument("decision exceeds configured byte limit");
    return result;
}

std::string digestOf(const std::string& json) {
    const auto digest = sha256(std::vector<std::uint8_t>(json.begin(), json.end()));
    std::ostringstream hex;
    hex.imbue(std::locale::classic());
    hex << std::hex << std::setfill('0');
    for (auto byte : digest) hex << std::setw(2) << static_cast<unsigned>(byte);
    return hex.str();
}

} // namespace

std::string canonicalDecisionHash(const DecisionRequest& request) {
    return digestOf(canonicalJson(request, false));
}

std::string canonicalCandidateHash(const DecisionRequest& request) {
    if (!request.details()) throw std::invalid_argument("candidate hash requires a canonical request");
    return digestOf(array(request.candidates(), candidate));
}

std::string serializeDecisionRequest(const DecisionRequest& request) {
    if (canonicalDecisionHash(request) != request.inputHash()) throw std::logic_error("decision hash does not match snapshot");
    return canonicalJson(request, true);
}

} // namespace economy
