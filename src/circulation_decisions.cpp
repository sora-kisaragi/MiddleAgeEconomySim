#include "core/runtime_goods.h"
#include "decision/decision_driver.h"

using namespace economy;

namespace {

class SelectedResponse final : public IDecisionPolicy {
public:
    explicit SelectedResponse(const DecisionResponse& response) : response_(response) {}
    DecisionResponse decide(const DecisionRequest&) const override { return response_; }
private:
    const DecisionResponse& response_;
};

} // namespace

void RuntimeGoods::enableDecisions(const std::string& run_id, const std::string& config_hash) {
    if (day_ || decision_driver_) throw std::logic_error("decision settings must precede daily processing");
    decision_driver_ = std::make_shared<DecisionDriver>(registry_, service_,
        DriverOptions{run_id, {config_hash, "traits.v1", "village.v1", "rule.v1"}},
        [&](std::uint64_t day, unsigned phase) { return GameTime(day, phase, ++sequence_); },
        [&] { return CommandId(++command_); });
    decision_driver_->useLocalActorOrder(local_order_trial_.reverse_job_seekers,
                                       local_order_trial_.reverse_household_buyers,
                                       local_order_trial_.reverse_input_buyers);
}

void RuntimeGoods::beginDecisionDay(std::uint64_t day) {
    if (decision_driver_) decision_driver_->beginDay(day);
}

std::vector<ActorId> RuntimeGoods::decisionOrder(unsigned phase, std::vector<ActorId> actors) {
    if (phase == 5 && local_order_trial_.reverse_input_buyers && (day_ != 1 || !decision_driver_)) {
        throw std::invalid_argument("local input order requires the configured opening day");
    }
    if (decision_driver_) return decision_driver_->enterPhase(phase, std::move(actors));
    return actors;
}

DecisionExecution RuntimeGoods::choose(const DecisionRequest& request, const IDecisionPolicy& policy) {
    if (decision_driver_) return decision_driver_->submit(request, policy);
    return DecisionInvocation(request, request.runId()).invokeLocal(policy, registry_, service_,
        [&] { return CommandId(++command_); });
}

DecisionExecution RuntimeGoods::choose(const DecisionRequest& request, const DecisionResponse& response) {
    return choose(request, SelectedResponse(response));
}
