#pragma once

#include "decision/decision_observation.h"
#include "decision/decision_policy.h"

namespace economy {

struct DecisionExecution {
    DecisionReceipt receipt;
    Candidate selected;
    std::optional<SettlementResult> settlement;
};

class DecisionOutcomeUnknown : public JournalOutcomeUnknown {
public:
    DecisionOutcomeUnknown(DecisionReceipt receipt, const std::string& reason)
        : JournalOutcomeUnknown(reason), receipt_(std::move(receipt)) {}
    const DecisionReceipt& receipt() const noexcept { return receipt_; }

private:
    DecisionReceipt receipt_;
};

// Owned by a trusted driver per invocation. The model response never supplies
// the transport run, mutable state handle, command ID or concrete action args.
class DecisionInvocation {
public:
    DecisionInvocation(DecisionRequest request, const std::string& transport_run);
    DecisionInvocation(const DecisionInvocation&) = delete;
    DecisionInvocation& operator=(const DecisionInvocation&) = delete;

    const DecisionRequest& request() const noexcept { return request_; }

    DecisionExecution receive(const ActorRegistry& registry, SettlementService& settlement,
                              const std::string& transport_run, const DecisionResponse& response,
                              const std::function<CommandId()>& allocate,
                              bool settle_employment = false);
    DecisionExecution invokeLocal(const IDecisionPolicy& policy, const ActorRegistry& registry,
                                  SettlementService& settlement, const std::function<CommandId()>& allocate);

private:
    friend class DecisionDriver;
    void validateAuthority(const ActorRegistry& registry, const SettlementService& settlement,
                           const std::string& transport_run) const;

    const DecisionRequest request_;
    bool received_ = false;
};

} // namespace economy
