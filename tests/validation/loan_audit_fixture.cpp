#include "core/runtime_goods.h"
#include "system/run_output.h"

#include <stdexcept>

using namespace economy;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto registry = ActorRegistry::fromSpecs({
        {"lender", "lender", ActorKind::Lender}, {"government", "government", ActorKind::Government},
        {"borrower", "borrower", ActorKind::Person}, {"receiver", "receiver", ActorKind::Person}});
    const auto lender = registry.actorByKey("lender").id;
    const auto borrower = registry.actorByKey("borrower").id;
    const auto receiver = registry.actorByKey("receiver").id;
    const std::map<AccountId, Money> cash{{registry.accountFor(lender).id, Money(1000)}};
    const ProductId wheat(1);
    const std::map<std::string, ProductId> names{{"小麦", wheat}};
    GoodsSetup setup;
    setup.products.insert(wheat);
    setup.food_units.emplace(wheat, Quantity(1));
    RuntimeGoods ledger(registry, setup, names, cash);
    RunOutput output(argv[1], "loan-audit", 39);
    output.writeOpening(registry, names, cash, setup, {}, {}, 0);
    ledger.startJournal(std::make_shared<SettlementJournal>(output.journalPath()), "loan-audit");
    const std::map<ActorId, Quantity> labor{{borrower, Quantity(8)}, {receiver, Quantity(8)}};
    for (std::uint64_t day = 1; day <= 39; ++day) {
        output.started(day);
        ledger.beginDay(day);
        ledger.beginDay();
        if (!ledger.startLaborDay(labor)) throw std::runtime_error("labor");
        if (day == 1) {
            if (!ledger.originateLoan(lender, borrower, 100, 500, 7, 2) || !ledger.transfer(borrower, receiver, 97)) {
                throw std::runtime_error("origin");
            }
        }
        if (day == 32 && !ledger.transfer(receiver, borrower, 12)) throw std::runtime_error("repayment cash");
        ledger.repayDueLoans();
        ledger.closeLaborDay();
        CommittedDayData closing;
        closing.reference_prices.emplace(wheat, Money(1));
        closing.next_labor_capacity = labor;
        closing.satisfaction = {{borrower, 0}, {receiver, 0}};
        ledger.commitDay(day, closing);
        output.writeCommitted(day, registry, ledger, closing);
    }
    output.finish();
}
