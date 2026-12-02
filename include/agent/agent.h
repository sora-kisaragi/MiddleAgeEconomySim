#ifndef AGENT_H
#define AGENT_H

#include <limits>
#include <optional>
#include <stdexcept>
#include <cstdint>
#include <vector>
#include <string>

#include "core/economy_types.h"
#include "core/runtime_goods.h"

class Agent {
public:
    std::optional<economy::ActorId> id;
    int64_t money;
    std::shared_ptr<RuntimeGoods> runtime_goods;

    Agent() : id(std::nullopt), money(0) {}
    virtual ~Agent() = default; // Add virtual destructor for polymorphic classes

    std::int64_t cash() const {
        return runtime_goods ? runtime_goods->cash(id.value()) : money;
    }
    void setOpeningCash(std::int64_t amount) {
        if (runtime_goods) throw std::logic_error("bound cash uses settlement commands");
        money = economy::Money(amount).value();
    }
    void addMoney(int64_t) {
        throw std::logic_error("cash changes require registered counterparties");
    }

    // Transfer nonnegative funds only when both balances can be updated safely.
    bool transferMoneyTo(Agent* recipient, int64_t amount);
    bool contributeCapital(Agent* business,std::int64_t amount) {
        if(!business || !runtime_goods || runtime_goods!=business->runtime_goods || !id || !business->id)return false;
        return runtime_goods->contributeCapital(*id,*business->id,amount);
    }

    // Agent interaction methods
    virtual bool canInteractWith(const Agent* other) const {
        return other != nullptr && other != this;
    }

    virtual bool directTrade(Agent* other, const std::string& item, int quantity, int64_t price);
    virtual bool requestLoan(Agent* lender, int64_t amount, float interest_rate);
    bool requestLoanBasisPoints(Agent* lender, int64_t amount, std::int64_t rate_basis_points);
    virtual bool provideService(Agent* client, const std::string& service, int64_t cost);
    
    // Virtual methods for different agent types to override
    virtual std::string getAgentType() const { return "Agent"; }
    virtual void updateState() {}
    virtual void dailyUpdate() {}

    // Transaction history management
    size_t getTransactionCount() const;
    void clearOldTransactions(size_t max_history = 1000);

};

#endif // AGENT_H
