#pragma once

#include "decision/decision_observation.h"
#include "decision/decision_policy.h"

#include <chrono>

namespace economy {

enum class SimulatedReplyStatus { Responded, Unavailable, TimedOut };

struct SimulatedReply {
    SimulatedReplyStatus status;
    std::string run_id;
    std::chrono::milliseconds elapsed{0};
    std::string body;
};

using SimulatedModel = std::function<SimulatedReply(const std::string& run_id,
    const std::string& request_json, std::chrono::milliseconds deadline)>;

enum class ModelOutcome { Accepted, Unavailable, TimedOut, Late, InvalidJson, InvalidSelection };

struct ArchivedModelChoice {
    std::string run_id;
    std::string decision_id;
    std::string input_hash;
    std::string candidate_hash;
    std::string candidate_id;
    ReasonCode reason;
    ModelOutcome outcome;
};

class MockModelPolicy final : public IDecisionPolicy {
public:
    MockModelPolicy(SimulatedModel model, const IDecisionPolicy& fallback, std::chrono::milliseconds time_limit);
    MockModelPolicy(SimulatedModel model, const IDecisionPolicy&& fallback, std::chrono::milliseconds time_limit) = delete;
    DecisionResponse decide(const DecisionRequest& request) const override;
    const std::vector<ArchivedModelChoice>& archive() const noexcept { return archive_; }

private:
    SimulatedModel model_;
    const IDecisionPolicy& fallback_;
    std::chrono::milliseconds time_limit_;
    mutable std::vector<ArchivedModelChoice> archive_;
    mutable std::map<std::pair<std::string, std::string>, std::size_t> resolved_;
};

class ReplayModelChoices final : public IDecisionPolicy {
public:
    explicit ReplayModelChoices(std::vector<ArchivedModelChoice> archive) : archive_(std::move(archive)) {}
    DecisionResponse decide(const DecisionRequest& request) const override;
    std::size_t remaining() const noexcept { return archive_.size() - index_; }

private:
    std::vector<ArchivedModelChoice> archive_;
    mutable std::size_t index_ = 0;
};

std::string encodeModelChoices(const std::vector<ArchivedModelChoice>& archive);
std::vector<ArchivedModelChoice> decodeModelChoices(const std::string& bytes);

} // namespace economy
