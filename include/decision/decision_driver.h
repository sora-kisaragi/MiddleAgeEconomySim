#pragma once

#include "decision/decision_execution.h"

class RuntimeGoods;

namespace economy {

using DecisionCandidates = std::function<std::vector<Candidate>(const Observation&)>;
using DecisionClock = std::function<GameTime(std::uint64_t, unsigned)>;

struct DriverOptions {
    std::string run_id;
    DecisionVersions versions;
    std::size_t max_candidates = 64;
    std::size_t max_serialized_bytes = 65536;
};

enum class SearchStop { Filled, BudgetExhausted, OffersExhausted, PolicyPass, SearchLimit, StaleState, UnitLimit };

struct PurchaseSearchResult {
    SearchStop stop;
    PurchaseIntent intent;
    std::vector<DecisionExecution> attempts;
};

class DecisionDriver {
public:
    DecisionDriver(const ActorRegistry& registry, SettlementService& settlement, DriverOptions options,
                   DecisionClock clock, std::function<CommandId()> allocate);

    void beginDay(std::uint64_t day);
    // Each call opens one wave. Phase 3 may have successive employer and worker waves.
    const std::vector<ActorId>& enterPhase(unsigned phase, std::vector<ActorId> actors);
    bool stopped() const noexcept { return stopped_; }

    std::optional<DecisionExecution> decide(ActorId actor, const std::string& slot, ObservationParameters parameters,
                                            const DecisionCandidates& candidates, const IDecisionPolicy& policy);
    // Existing stage planners supply canonical requests from the same ledger and clock.
    DecisionExecution submit(const DecisionRequest& request, const IDecisionPolicy& policy);
    PurchaseSearchResult search(ActorId actor, const std::string& slot, ObservationParameters parameters,
                                const DecisionCandidates& candidates, const IDecisionPolicy& policy,
                                std::optional<std::size_t> max_attempts = std::nullopt);

private:
    friend class ::RuntimeGoods;
    // Only the in-memory RuntimeGoods trial, which rejects journaling, can
    // configure these overrides. Public driver options remain replay-safe.
    void useLocalActorOrder(bool job_seekers, bool household_buyers, bool input_buyers = false) noexcept {
        reverse_job_seekers_ = job_seekers;
        reverse_household_buyers_ = household_buyers;
        reverse_input_buyers_ = input_buyers;
    }
    void enterSlot(ActorId actor, const std::string& slot);
    GameTime nextTime();
    std::string idFor(ActorId actor, const std::string& slot, GameTime time) const;
    std::optional<DecisionExecution> invoke(ActorId actor, const std::string& slot,
        const ObservationParameters& parameters, const DecisionCandidates& candidates, const IDecisionPolicy& policy,
        const std::optional<DecisionReceipt>& previous, std::optional<GameTime> initial_time = std::nullopt,
        const std::function<bool()>& refresh_allowed = {});
    DecisionExecution settleChoice(const DecisionRequest& request, const DecisionResponse& response);
    void record(DecisionTrace trace);

    const ActorRegistry& registry_;
    SettlementService& settlement_;
    DriverOptions options_;
    DecisionClock clock_;
    std::function<CommandId()> allocate_;
    std::uint64_t day_ = 0;
    unsigned phase_ = 0;
    std::uint64_t last_sequence_ = 0;
    std::vector<ActorId> actors_;
    std::set<ActorId> phase_actors_;
    std::set<std::pair<ActorId, std::string>> slots_;
    struct SearchScope {
        std::map<QuoteId, Quote> offers;
        std::size_t limit;
    };
    std::map<IntentId, SearchScope> searches_;
    std::size_t actor_index_ = 0;
    bool stopped_ = false;
    bool reverse_job_seekers_ = false;
    bool reverse_household_buyers_ = false;
    bool reverse_input_buyers_ = false;
};

class RecordedDecisionPolicy final : public IDecisionPolicy {
public:
    explicit RecordedDecisionPolicy(std::vector<DecisionTrace> traces);
    DecisionResponse decide(const DecisionRequest& request) const override;
    std::size_t remaining() const noexcept { return choices_.size() - next_; }

private:
    std::vector<DecisionTrace> choices_;
    mutable std::size_t next_ = 0;
};

} // namespace economy
