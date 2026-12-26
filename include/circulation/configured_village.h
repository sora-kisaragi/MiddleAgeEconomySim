#pragma once

#include "circulation/economic_conditions.h"
#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/households.h"
#include "circulation/input_procurement.h"
#include "circulation/merchant_handling.h"
#include "circulation/primary_production.h"
#include "circulation/processing.h"
#include "circulation/standard_fixture.h"
#include "circulation/standard_experiment.h"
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

struct LocalOpeningSupplyNotice {
    ActorId seller;
    ProductId product;
    Quantity maximum;
};

struct LocalWholesalePrice {
    ActorId seller;
    ProductId product;
    std::uint64_t effective_day;
    Money price;
};

class ConfiguredVillage {
public:
    explicit ConfiguredVillage(Money household_opening_cash = Money(25), Money enterprise_opening_cash = Money(100),
                               VillageExercise exercise = VillageExercise::FreeMarket);
    // Explicit fixture for local four-person comparisons; the normal CLI does not use this overload.
    explicit ConfiguredVillage(FourPersonFixture local_fixture);
    explicit ConfiguredVillage(StandardVillageInput input, VillageConditionId condition = VillageConditionId::Baseline);
    const FourPersonFixture& fixture() const noexcept { return fixture_; }
    GoodsSetup goodsSetup() const;
    std::string sourceConfigurationHash() const { return standard_ ? standard_->input_hash : std::string{}; }
    void initialize(std::vector<Person>& people, std::vector<Business>& businesses,
                    Government& government, LoanProvider& lender, Market& market) const;
    void install(RuntimeGoods& goods) const;
    VillageDay prepare(std::uint64_t day, const RuntimeGoods& goods, bool observe_primary_inputs = false) const;
    // Four-person opening-day trial only. This changes a planning estimate, not a live quote or reservation.
    VillageDay prepareOpeningSupplyTrial(std::uint64_t day, const RuntimeGoods& goods,
                                        std::optional<LocalOpeningSupplyNotice> notice) const;
    Quantity wheatCapacity(std::uint64_t day) const;
    void fund(std::uint64_t day, RuntimeGoods& goods, const LoanProvider& lender) const;
    void distribute(std::uint64_t day, RuntimeGoods& goods) const;
    void close(VillageDay& day, RuntimeGoods& goods, Market& market);
    void closeWithLocalWholesalePrice(VillageDay& day, RuntimeGoods& goods, Market& market,
                                      LocalWholesalePrice price);

private:
    void closeWithPrice(VillageDay& day, RuntimeGoods& goods, Market& market,
                        const std::optional<LocalWholesalePrice>& local_price);
    void initializeProjection();
    const MerchantPreferenceRanges& merchantPreferences() const;
    ActorId actor(const std::string& key) const { return fixture_.registry.actorByKey(key).id; }
    std::vector<MaterialOffer> expectedProducerInputs(std::uint64_t day) const;
    std::map<ActorId, BusinessPlan> plan(std::uint64_t day, const RuntimeGoods& goods) const;
    std::map<ActorId, BusinessPlan> plan(std::uint64_t day, const RuntimeGoods& goods,
                                        const std::vector<MaterialOffer>& expected_inputs) const;
    VillageDay prepareWithNotice(std::uint64_t day, const RuntimeGoods& goods, bool observe_primary_inputs,
                                 const std::optional<LocalOpeningSupplyNotice>& notice) const;
    std::pair<std::string, FixtureQuote> retailListing(ActorId merchant) const;
    MerchantProductFacts merchantFacts(ActorId merchant, std::uint64_t day, const RuntimeGoods& goods) const;
    Quantity wheatCapacity(ActorId farm, std::uint64_t day) const;

    FourPersonFixture fixture_;
    VillageExercise exercise_;
    std::optional<StandardVillagePolicy> standard_;
    VillageConditionId condition_ = VillageConditionId::Baseline;
    std::map<ActorId, DatedQuantityLimit> production_windows_;
    std::optional<DatedQuantityLimit> food_need_window_;
    std::optional<Money> intervention_retail_floor_;
    std::string config_hash_;
    std::map<ActorId, LifeState> people_;
    VillageCondition village_;
    std::map<ActorId, OperatingDayState> operations_;
    std::map<ActorId, BusinessPlan> next_plans_;
    std::map<std::string, Money> prices_;
    std::map<ActorId, NextShopData> next_shops_;
};

} // namespace economy::circulation
