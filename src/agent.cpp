#include "agent/agent.h"
#include <cmath>
#include <iostream>

bool Agent::transferMoneyTo(Agent* recipient, int64_t amount) {
    if (runtime_goods || (recipient && recipient->runtime_goods)) {
        if (!recipient || !runtime_goods || runtime_goods != recipient->runtime_goods || !id || !recipient->id)
            return false;
        return runtime_goods->transfer(*id, *recipient->id, amount);
    }
    return false; // Unbound objects are initialization drafts, not executable accounts.
}

bool Agent::directTrade(Agent* other, const std::string& item, int quantity, int64_t price) {
    if(!other || other==this || !runtime_goods || runtime_goods!=other->runtime_goods || !id || !other->id ||
        quantity<=0 || price<=0 || item.empty()) return false;
    try {
        const auto ceiling=economy::checkedMultiply(price,quantity);
        return runtime_goods->purchase(*id,*other->id,item,quantity,ceiling);
    } catch(const std::out_of_range&) { return false; }
      catch(const std::invalid_argument&) { return false; }
      catch(const std::overflow_error&) { return false; }
}

bool Agent::requestLoan(Agent*, int64_t, float) {
    return false; // Floating rates and cash-only loan simulation are retired.
}

bool Agent::requestLoanBasisPoints(Agent* lender, int64_t amount, std::int64_t rate_basis_points) {
    if (!canInteractWith(lender) || !runtime_goods || runtime_goods != lender->runtime_goods ||
        !id || !lender->id) return false;
    return runtime_goods->originateLoan(*lender->id,*id,amount,rate_basis_points);
}

bool Agent::provideService(Agent* client, const std::string& service, int64_t cost) {
    if (!canInteractWith(client) || cost < 0) return false;
    if(runtime_goods && client->runtime_goods==runtime_goods && id && client->id &&
        (service=="労働" || service=="work" || service=="labor") && runtime_goods->isEmployer(*client->id))
        return runtime_goods->grantLabor(*client->id,*id,1,cost);
    if (!client->transferMoneyTo(this, cost)) return false;
    std::cout << "Service provided: " << service << " for " << cost << " coins" << std::endl;
    return true;
}

size_t Agent::getTransactionCount() const {
    return 0; // Simplified for now
}

void Agent::clearOldTransactions(size_t max_history) {
    // Simplified for now
}
