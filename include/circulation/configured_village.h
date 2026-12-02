#pragma once

#include "circulation/economic_conditions.h"
#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/households.h"
#include "circulation/input_procurement.h"
#include "circulation/merchant_handling.h"
#include "circulation/primary_production.h"
#include "circulation/processing.h"
#include "system/simulation.h"

namespace economy::circulation {

struct VillageDay {
    EmploymentCycle employment;
    PrimaryProductionCycle primary;
    ProcurementCycle procurement;
    ProcessingCycle processing;
    MerchantRestockCycle restock;
    HouseholdCycle households;
    EconomicCycle economic;

    CirculationDayStages stages() {
        return {&employment, &primary, &procurement, &processing, &restock, &households, &economic};
    }
};

// A fixed integration fixture for the normal CLI. Its values are kept
// separate from the planned population and long-run calibration.
enum class VillageExercise { FreeMarket, Control, WheatShock };

class ConfiguredVillage {
public:
    explicit ConfiguredVillage(Money household_opening_cash = Money(25), Money enterprise_opening_cash = Money(100),
                               VillageExercise exercise = VillageExercise::FreeMarket);
    const FourPersonFixture& fixture() const noexcept { return fixture_; }
    GoodsSetup goodsSetup() const;
    void initialize(std::vector<Person>& people, std::vector<Business>& businesses,
                    Government& government, LoanProvider& lender, Market& market) const;
    void install(RuntimeGoods& goods) const;
    VillageDay prepare(std::uint64_t day, const RuntimeGoods& goods) const;
    Quantity wheatCapacity(std::uint64_t day) const;
    void fund(std::uint64_t day, RuntimeGoods& goods, const LoanProvider& lender) const;
    void distribute(std::uint64_t day, RuntimeGoods& goods) const;
    void close(VillageDay& day, RuntimeGoods& goods, Market& market);

private:
    ActorId actor(const std::string& key) const { return fixture_.registry.actorByKey(key).id; }
    std::map<ActorId, BusinessPlan> plan(std::uint64_t day, const RuntimeGoods& goods) const;
    MerchantProductFacts merchantFacts(std::uint64_t day, const RuntimeGoods& goods) const;

    FourPersonFixture fixture_;
    VillageExercise exercise_;
    std::string config_hash_;
    std::map<ActorId, LifeState> people_;
    VillageCondition village_;
    std::map<ActorId, OperatingDayState> operations_;
    std::map<ActorId, BusinessPlan> next_plans_;
    std::map<std::string, Money> prices_;
    std::optional<NextShopData> next_shop_;
};

} // namespace economy::circulation
