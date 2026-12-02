#include "decision/decision_response_json.h"
#include "strict_json.h"

#include <array>

namespace economy {
namespace {

[[noreturn]] void invalid() { throw std::invalid_argument("invalid decision.v1 JSON response"); }

ReasonCode parseReason(const std::string& value) {
    constexpr std::array<const char*, 11> names = {
        "FOOD_PRIORITY", "PREFERENCE", "WORK_INCOME", "RESTOCK", "MARGIN",
        "CASH_RESERVE", "FINANCE_GAP", "PRODUCTION_TARGET", "PRICE_TARGET",
        "OPERATING_CONDITION", "NO_ACTION"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (value == names[i]) return static_cast<ReasonCode>(i);
    }
    invalid();
}
} // namespace

DecisionResponse parseDecisionResponseJson(const std::string& json) {
    const auto parsed = strict_json::parse(json, 4096);
    const auto& fields = parsed.as<strict_json::Value::Object>();
    if (fields.size() != 5 || !fields.count("schema_version") ||
        !fields.count("decision_id") || !fields.count("input_hash") ||
        !fields.count("candidate_id") || !fields.count("reason_code")) invalid();
    const auto& version = fields.at("schema_version").text();
    const auto& decision_id = fields.at("decision_id").text();
    const auto& input_hash = fields.at("input_hash").text();
    const auto& candidate_id = fields.at("candidate_id").text();
    if (version != "decision.v1" || !validDecisionId(decision_id) ||
        !validHash(input_hash) || !validDecisionId(candidate_id)) invalid();
    return {version, decision_id, input_hash, candidate_id, parseReason(fields.at("reason_code").text())};
}

} // namespace economy
