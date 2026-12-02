#include "decision/mock_model_policy.h"
#include "decision/decision_response_json.h"
#include "strict_json.h"

#include <sstream>

namespace economy {
namespace {

constexpr std::size_t archive_limit = 1024 * 1024;
constexpr std::array<const char*, 6> outcomes{
    "ACCEPTED", "UNAVAILABLE", "TIMED_OUT", "LATE", "INVALID_JSON", "INVALID_SELECTION"};

const char* outcomeName(ModelOutcome outcome) {
    return outcomes.at(static_cast<std::size_t>(outcome));
}

template <typename Enum, typename Names>
Enum parseName(const Names& names, const std::string& name) {
    const auto found = std::find(names.begin(), names.end(), name);
    if (found == names.end()) throw std::invalid_argument("unknown archived decision result");
    return static_cast<Enum>(found - names.begin());
}

std::string quote(std::string_view value) {
    std::string output(1, '"');
    for (const auto character : value) {
        if (character == '"' || character == '\\') output.push_back('\\');
        output.push_back(character);
    }
    output.push_back('"');
    return output;
}

void validate(const ArchivedModelChoice& choice) {
    if (!validDecisionId(choice.run_id) || !validDecisionId(choice.decision_id) ||
        !validDecisionId(choice.candidate_id) || !validHash(choice.input_hash) || !validHash(choice.candidate_hash)) {
        throw std::invalid_argument("invalid archived selection");
    }
    (void)decisionReasonName(choice.reason);
    (void)outcomeName(choice.outcome);
}

DecisionResponse restore(const ArchivedModelChoice& choice, const DecisionRequest& request, std::string_view digest,
                         bool same_run) {
    if ((same_run && choice.run_id != request.runId()) || choice.decision_id != request.decisionId() ||
        choice.input_hash != request.inputHash() || choice.candidate_hash != digest) {
        throw std::invalid_argument("saved selection does not match input and candidate hashes");
    }
    DecisionResponse response{"decision.v1", request.decisionId(), request.inputHash(), choice.candidate_id, choice.reason};
    selectCandidate(request, response, request.stateVersion());
    return response;
}

ModelOutcome readReply(const SimulatedReply& reply, std::chrono::milliseconds limit, const DecisionRequest& request,
                       std::optional<DecisionResponse>& selection) {
    if (reply.status == SimulatedReplyStatus::Unavailable) return ModelOutcome::Unavailable;
    if (reply.status == SimulatedReplyStatus::TimedOut) return ModelOutcome::TimedOut;
    if (reply.status != SimulatedReplyStatus::Responded || reply.elapsed.count() < 0 || reply.run_id != request.runId()) {
        return ModelOutcome::InvalidSelection;
    }
    if (reply.elapsed >= limit) return ModelOutcome::Late;
    try {
        selection = parseDecisionResponseJson(reply.body);
    } catch (const std::invalid_argument&) {
        return ModelOutcome::InvalidJson;
    }
    try {
        (void)selectCandidate(request, *selection, request.stateVersion());
    } catch (const std::invalid_argument&) {
        selection.reset();
        return ModelOutcome::InvalidSelection;
    }
    return ModelOutcome::Accepted;
}

} // namespace

MockModelPolicy::MockModelPolicy(SimulatedModel model, const IDecisionPolicy& fallback,
    std::chrono::milliseconds time_limit)
    : model_(std::move(model)), fallback_(fallback), time_limit_(time_limit) {
    if (!model_ || time_limit_.count() <= 0) throw std::invalid_argument("mock model needs a positive deadline");
}

DecisionResponse MockModelPolicy::decide(const DecisionRequest& request) const {
    const auto request_json = serializeDecisionRequest(request);
    const auto digest = canonicalCandidateHash(request);
    const auto key = std::make_pair(request.runId(), request.decisionId());
    if (const auto found = resolved_.find(key); found != resolved_.end()) {
        return restore(archive_.at(found->second), request, digest, true);
    }
    const auto reply = model_(request.runId(), request_json, time_limit_);
    std::optional<DecisionResponse> offered;
    const auto status = readReply(reply, time_limit_, request, offered);
    auto response = offered ? std::move(*offered) : fallback_.decide(request);
    selectCandidate(request, response, request.stateVersion());
    archive_.push_back({request.runId(), request.decisionId(), request.inputHash(), digest,
        response.candidate_id, response.reason_code, status});
    try {
        resolved_.emplace(key, archive_.size() - 1);
    } catch (...) {
        archive_.pop_back();
        throw;
    }
    return response;
}

DecisionResponse ReplayModelChoices::decide(const DecisionRequest& request) const {
    if (index_ >= archive_.size()) throw std::invalid_argument("saved choices are exhausted");
    const auto& choice = archive_[index_];
    validate(choice);
    const auto response = restore(choice, request, canonicalCandidateHash(request), false);
    ++index_;
    return response;
}

std::string encodeModelChoices(const std::vector<ArchivedModelChoice>& archive) {
    std::ostringstream out;
    out << "{\"schema\":\"model-choices.v1\",\"choices\":[";
    bool first = true;
    for (const auto& choice : archive) {
        validate(choice);
        if (!first) out << ',';
        first = false;
        out << "{\"run_id\":" << quote(choice.run_id)
            << ",\"decision_id\":" << quote(choice.decision_id)
            << ",\"input_hash\":" << quote(choice.input_hash)
            << ",\"candidate_hash\":" << quote(choice.candidate_hash)
            << ",\"candidate_id\":" << quote(choice.candidate_id)
            << ",\"reason\":" << quote(decisionReasonName(choice.reason))
            << ",\"outcome\":" << quote(outcomeName(choice.outcome)) << '}';
    }
    out << "]}";
    auto data = out.str();
    if (data.size() > archive_limit) throw std::invalid_argument("model choice archive exceeds byte limit");
    return data;
}

std::vector<ArchivedModelChoice> decodeModelChoices(const std::string& bytes) {
    const auto root = strict_json::parse(bytes, archive_limit);
    if (root.as<strict_json::Value::Object>().size() != 2 || root.get("schema").text() != "model-choices.v1") {
        throw std::invalid_argument("invalid model choice archive");
    }
    std::vector<ArchivedModelChoice> result;
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto& row : root.get("choices").as<strict_json::Value::List>()) {
        if (row.as<strict_json::Value::Object>().size() != 7) throw std::invalid_argument("wrong archived choice fields");
        ArchivedModelChoice choice{row.get("run_id").text(), row.get("decision_id").text(), row.get("input_hash").text(),
            row.get("candidate_hash").text(), row.get("candidate_id").text(),
            parseName<ReasonCode>(decision_reason_names, row.get("reason").text()),
            parseName<ModelOutcome>(outcomes, row.get("outcome").text())};
        validate(choice);
        if (!seen.emplace(choice.run_id, choice.decision_id).second) throw std::invalid_argument("duplicate archived choice");
        result.push_back(std::move(choice));
    }
    return result;
}

} // namespace economy
