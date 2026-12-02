#pragma once

#include "core/settlement_service.h"
#include "decision/decision_contract.h"

namespace economy {

struct DecisionVersions {
    std::string config;
    std::string traits;
    std::string candidates;
    std::string policy;
};

struct ObservedInventory { ProductId product; Quantity quantity; Money book_value; };

struct ObservedSelf {
    Money cash{0};
    std::vector<ObservedInventory> inventory;
    std::vector<ToolRecord> tools;
    std::vector<LoanRecord> contracts;
    Quantity labor_capacity{0};
    Quantity labor_allocated{0};
    Quantity labor_consumed{0};
    OperatingStatus operating_status = OperatingStatus::Active;
};

struct ObservedObjective {
    std::string purpose;
    std::optional<IntentId> intent;
    std::optional<ProductId> product;
    Quantity required{0};
    Quantity secured{0};
    Quantity remaining{0};
    Quantity purchased_units{0};
    Quantity remaining_units{0};
    std::uint64_t intent_version = 0;
    Money budget{0};
    Money spent{0};
};

struct ObservedQuote { Quote quote; Quantity available; };
struct ObservedJobOffer {
    JobOfferId id;
    ActorId employer;
    Money gross_wage;
    Quantity slots;
    std::string role;
    std::uint64_t day;
    std::uint64_t version;
};
struct ObservedLoanOffer {
    LoanOfferId id;
    ActorId lender;
    Money maximum;
    std::int64_t bps;
    std::uint64_t day;
    std::uint64_t version;
    std::int64_t grace_days = 7;
};

struct DecisionHistory {
    std::uint64_t start_day = 0;
    std::uint64_t end_day = 0;
    std::uint64_t observations = 0;
    Money sales{0};
    Money income{0};
    Money spending{0};
    std::optional<ActorId> last_employer;
    Quantity shortage{0};
};

enum class ForecastSource { InitialConfig, CommittedHistory };
struct DecisionForecast {
    ForecastSource source = ForecastSource::InitialConfig;
    std::uint64_t observations = 0;
    Quantity demand{0};
    Money net_income{0};
    Money expense{0};
    Money repayable{0};
};

struct DecisionConstraints {
    Quantity max_quantity{0};
    Money max_amount{0};
    bool eligible_for_loan = false;
    std::vector<TradeChannel> channels;
    std::map<ProductId, std::pair<Money, Money>> price_bounds;
    std::set<std::string> allowed_recipes;
};

struct Observation {
    ObservedSelf self;
    ObservedObjective objective;
    std::vector<ObservedQuote> quotes;
    std::vector<ObservedJobOffer> jobs;
    std::vector<ObservedLoanOffer> loan_offers;
    DecisionHistory history;
    DecisionForecast forecast;
    DecisionConstraints constraints;
};

enum class ReceiptStatus { Passed, Prepared, Applied, Partial, Rejected, Unknown };
struct DecisionReceipt {
    std::string decision_id;
    std::string candidate_id;
    ReceiptStatus status;
    std::optional<CommandId> command;
    ReasonCode reason = ReasonCode::NoAction;
    std::optional<OrderId> order = std::nullopt;
    std::optional<IntentId> intent = std::nullopt;
    std::optional<SettlementReason> settlement_reason = std::nullopt;
    std::optional<Quantity> filled_quantity = std::nullopt;
    std::optional<Quantity> remaining_quantity = std::nullopt;
    std::optional<Money> spent_amount = std::nullopt;
    std::optional<Money> remaining_budget = std::nullopt;
    std::optional<std::uint64_t> state_version_before = std::nullopt;
    std::optional<std::uint64_t> state_version_after = std::nullopt;
};

struct ObservationParameters {
    std::string purpose;
    std::optional<IntentId> existing_intent;
    std::optional<ProductId> target_product;
    Quantity required{0};
    Money budget{0};
    Quantity life_capacity{0};
    OperatingStatus operating_status = OperatingStatus::Active;
    std::vector<ObservedJobOffer> public_jobs;
    std::vector<ObservedLoanOffer> public_loans;
    DecisionHistory history;
    DecisionForecast forecast;
    DecisionConstraints constraints;
    std::set<QuoteId> excluded_quotes{};
};

struct DecisionDetails {
    std::string slot;
    DecisionVersions versions;
    std::optional<Personality> personality;
    Observation observation;
    std::optional<DecisionReceipt> previous_result;
    std::size_t max_serialized_bytes;
};

struct DecisionDraft {
    std::string run_id;
    // Stable driver identifier including day, phase, actor, slot and the
    // revision of this observation or attempt, e.g. d8.p8.a2.food.r1.
    std::string decision_id;
    ActorId actor;
    GameTime time;
    std::string slot;
    DecisionVersions versions;
    ObservationParameters parameters;
    std::vector<Candidate> candidates;
    std::optional<DecisionReceipt> previous_result = std::nullopt;
    std::size_t max_candidates = 64;
    std::size_t max_serialized_bytes = 65536;
};

Observation buildObservation(const ActorRegistry& registry, const SettlementService& settlement,
                             ActorId actor, GameTime time, ObservationParameters parameters);
DecisionRequest makeDecisionRequest(const ActorRegistry& registry, const SettlementService& settlement,
                                    DecisionDraft draft);
std::string serializeDecisionRequest(const DecisionRequest& request);
std::string canonicalCandidateHash(const DecisionRequest& request);

} // namespace economy
