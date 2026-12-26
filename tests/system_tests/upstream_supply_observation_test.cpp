#include "circulation/configured_village.h"

#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <tuple>

namespace economy::circulation {
namespace {

struct UpstreamTrial {
    std::string journal;
    std::vector<PrimaryInputSupplyRow> sellers;
    std::map<ProductId, Money> offers;
    Quantity bakery_plan{0};
    Money bakery_material_ceiling{0};
    BusinessBudget budget;
    std::int64_t labor_granted = 0, labor_used = 0;
    std::int64_t gross = 0, net = 0, tax = 0;
    std::int64_t material_batches = 0, material_spending = 0, bread = 0, food_fulfilled = 0;
    std::map<ActorId, Quantity> resident_food;
};

enum class OpeningRoute { Ordinary, LocalWithoutNotice, LocalWithNotice };

void runUpstreamDay(bool restrict_farm, bool observe, UpstreamTrial& output,
                    OpeningRoute route = OpeningRoute::Ordinary) {
    ConfiguredVillage village(Money(0));
    const auto& fixture = village.fixture();
    const auto actor = [&](const char* key) { return fixture.registry.actorByKey(key).id; };
    const auto farm = actor("farm"), bakery = actor("bakery");
    auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                                 fixture.opening_cash, fixture.fiscal);
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    std::vector<TradeRoute> routes;
    village.initialize(people, businesses, government, lender, market);
    village.install(*runtime);
    for (auto& person : people) person.runtime_goods = runtime;
    for (auto& business : businesses) business.runtime_goods = runtime;
    government.runtime_goods = lender.runtime_goods = runtime;
    market.bindGoods(runtime);

    const auto path = std::filesystem::temp_directory_path() /
        ("upstream-u0-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    runtime->startJournal(std::make_shared<SettlementJournal>(path), "upstream-u0");
    runtime->beginDay(1);
    const auto restricted = route == OpeningRoute::LocalWithNotice;
    const auto wheat = fixture.settings.values().products.wheat;
    auto day = route == OpeningRoute::Ordinary
        ? village.prepare(1, *runtime, observe)
        : village.prepareOpeningSupplyTrial(1, *runtime, restricted
              ? std::optional<LocalOpeningSupplyNotice>{{farm, wheat, Quantity(0)}} : std::nullopt);
    const auto& plan = day.procurement.plans.at(bakery).operation;
    output.bakery_plan = plan.planned_batches;
    output.bakery_material_ceiling = plan.budget.materials;
    output.budget = plan.budget;
    if (!restricted) {
        ASSERT_GT(output.bakery_plan.value(), 0);
    }
    auto& work = day.employment.plan;
    work.allowed_employers = {{actor("p0"), {actor("forest")}}, {actor("p1"), {farm}},
                              {actor("p2"), {actor("merchant")}}, {actor("p3"), {bakery}}};
    ASSERT_EQ(work.businesses.count(farm), 1U);
    if (restrict_farm) {
        work.businesses.erase(farm);
        work.allowed_employers.erase(actor("p1"));
        work.looking_for_work.erase(actor("p1"));
    }

    if (observe) {
        // A diagnostic buffer must not carry any previous execution into the new day's reading.
        ASSERT_TRUE(day.procurement.supply_observation);
        auto& diagnostic = *day.procurement.supply_observation;
        diagnostic.procurement_completed = true;
        for (auto& row : diagnostic.sellers) {
            row.actual_output = Quantity(11);
            row.available_before_procurement = Quantity(12);
            row.sold = Quantity(13);
        }
    }
    auto stages = day.stages();
    stages.funding = [&] { village.fund(1, *runtime, lender); };
    stages.distribution = [&] { village.distribute(1, *runtime); };
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(stages)));
    village.close(day, *runtime, market);
    runtime->commitDay(1);
    ASSERT_EQ(runtime->ledger().lastCommittedDay(), 1U);
    ASSERT_TRUE(runtime->audit());
    EXPECT_EQ(runtime->totalCash(), fixture.cash_total.value());
    EXPECT_TRUE(runtime->loans().empty());
    EXPECT_TRUE(runtime->loanHistory().empty());
    std::int64_t payroll_slots = 0;
    for (const auto& slot : runtime->laborSlots()) {
        if (restrict_farm) {
            EXPECT_NE(slot.employer, farm);
        }
        if (slot.employer == bakery) {
            output.labor_granted += slot.granted.value();
            output.labor_used += slot.consumed.value();
            payroll_slots += slot.paid_wage.value();
        }
    }
    for (const auto& income : runtime->ledger().incomeHistory()) {
        if (income.kind == IncomeKind::Wage && income.payer == bakery) {
            output.gross += income.gross.value();
            output.net += income.net.value();
            output.tax += income.tax.value();
        }
    }
    EXPECT_EQ(output.gross, payroll_slots);
    EXPECT_LE(output.gross, output.budget.wages.value());
    EXPECT_LE(output.labor_used, output.labor_granted);
    EXPECT_EQ(output.gross, output.net + output.tax);
    for (const auto& resident : runtime->ledger().lastCommittedData().life) {
        output.resident_food.emplace(resident.first, resident.second.fulfilled);
        output.food_fulfilled += resident.second.fulfilled.value();
    }
    EXPECT_EQ(output.resident_food.size(), 4U);

    if (observe) {
        ASSERT_TRUE(day.procurement.supply_observation);
        ASSERT_TRUE(day.procurement.supply_observation->procurement_completed);
        ASSERT_EQ(day.procurement.supply_observation->sellers.size(), 2U);
        const auto& ledger = runtime->ledger();
        const auto& actual = day.procurement.results.at(bakery);
        const auto& baked = day.processing.produced.at(bakery);
        const auto trades = runtime->trades();
        const auto goods = ledger.goodsHistory();
        std::int64_t bakery_spending = 0, bread_made = 0;
        for (const auto& row : goods) {
            if (row.time.phase == 6 && row.actor_id == bakery && row.kind == GoodsEntryKind::Production) {
                bread_made += row.quantity.value();
            }
        }
        for (const auto& row : day.procurement.supply_observation->sellers) {
            const auto quote = ledger.findQuote(row.seller, row.product, 1, TradeChannel::ProducerInput);
            ASSERT_TRUE(quote);
            output.offers.emplace(row.product, quote->unit_price);
            EXPECT_EQ(row.planning_unit_price, quote->unit_price);
            EXPECT_EQ(row.planning_offer, restricted && row.seller == farm ? Quantity(0) : row.capacity_offer);
            std::int64_t sold = 0, made = 0;
            for (const auto& trade : trades) {
                if (trade.time.phase != 5 || trade.quote_id != quote->id) continue;
                sold += trade.quantity.value();
                if (trade.buyer == bakery) bakery_spending += trade.amount.value();
            }
            for (const auto& entry : goods) {
                if (entry.time.phase == 4 && entry.actor_id == row.seller &&
                    entry.product_id == row.product && entry.kind == GoodsEntryKind::Production) {
                    made += entry.quantity.value();
                }
            }
            EXPECT_EQ(row.actual_output.value(), made);
            EXPECT_EQ(row.available_before_procurement, row.opening_stock.add(row.actual_output));
            EXPECT_EQ(row.sold.value(), sold);
            EXPECT_LE(row.sold.value(), row.available_before_procurement.value());
            EXPECT_GT(row.capacity_offer.value(), 0);
            if (row.seller == farm) {
                if (restrict_farm) {
                    EXPECT_EQ(row.actual_output.value(), 0);
                } else {
                    EXPECT_GT(row.actual_output.value(), 0);
                }
            }
            std::cout << "U0_SELLER," << restrict_farm << ',' << row.seller.value() << ',' << row.product.value()
                      << ',' << quote->unit_price.value() << ',' << row.capacity_offer.value() << ','
                      << row.planned_output.value() << ',' << row.opening_stock.value() << ',' << row.actual_output.value()
                      << ',' << row.available_before_procurement.value() << ',' << row.sold.value() << '\n';
        }
        EXPECT_LE(actual.planned_batches.value(), output.bakery_plan.value());
        EXPECT_LE(actual.planned_batches.value(), actual.batches_with_labor.value());
        EXPECT_EQ(actual.material_spending.value(), bakery_spending);
        EXPECT_LE(bakery_spending, output.bakery_material_ceiling.value());
        EXPECT_EQ(baked.output.value(), bread_made);
        EXPECT_LE(baked.batches.value(), actual.batches_with_materials.value());
        output.material_batches = actual.batches_with_materials.value();
        output.material_spending = bakery_spending;
        output.bread = bread_made;
        std::cout << "U0_BUYER," << restrict_farm << ',' << output.bakery_plan.value() << ','
                  << output.bakery_material_ceiling.value() << ',' << actual.batches_with_labor.value() << ','
                  << actual.planned_batches.value() << ',' << actual.batches_with_materials.value() << ',' << bakery_spending << ',' << baked.batches.value()
                  << ',' << bread_made << '\n';
        output.sellers = day.procurement.supply_observation->sellers;
    } else {
        EXPECT_FALSE(day.procurement.supply_observation);
    }
    std::ifstream journal(path, std::ios::binary);
    output.journal.assign(std::istreambuf_iterator<char>(journal), std::istreambuf_iterator<char>());
    ASSERT_FALSE(output.journal.empty());
}

TEST(UpstreamSupplyObservationTest, SeparatesCapacityPlanAvailabilityAndPaidOrdersWithoutChangingSettlement) {
    UpstreamTrial control, restricted, off;
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(false, true, control));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(true, true, restricted));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(false, false, off));
    ASSERT_EQ(control.sellers.size(), restricted.sellers.size());
    const auto basis = [](const auto& row) {
        return std::tie(row.seller, row.product, row.capacity_offer, row.planned_output, row.opening_stock);
    };
    for (std::size_t i = 0; i < control.sellers.size(); ++i) {
        EXPECT_EQ(basis(control.sellers[i]), basis(restricted.sellers[i]));
    }
    EXPECT_EQ(control.offers, restricted.offers);
    EXPECT_EQ(control.bakery_plan, restricted.bakery_plan);
    EXPECT_EQ(control.bakery_material_ceiling, restricted.bakery_material_ceiling);
    EXPECT_EQ(control.journal, off.journal);
}

TEST(UpstreamSupplyObservationTest, SeparatesAnOpeningSupplyNoticeFromTheRealFarmOutage) {
    UpstreamTrial base, normal, wrong, missed, correct;
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(false, true, base));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(false, true, normal, OpeningRoute::LocalWithoutNotice));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(false, true, wrong, OpeningRoute::LocalWithNotice));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(true, true, missed, OpeningRoute::LocalWithoutNotice));
    ASSERT_NO_FATAL_FAILURE(runUpstreamDay(true, true, correct, OpeningRoute::LocalWithNotice));
    EXPECT_EQ(base.journal, normal.journal);
    for (const auto* trial : {&normal, &wrong, &missed, &correct}) {
        EXPECT_EQ(trial->offers, base.offers);
        ASSERT_EQ(trial->sellers.size(), base.sellers.size());
        for (std::size_t i = 0; i < trial->sellers.size(); ++i) {
            const auto& expected = base.sellers[i];
            const auto& actual = trial->sellers[i];
            EXPECT_EQ(std::tie(actual.seller, actual.product, actual.capacity_offer, actual.planned_output,
                               actual.planning_unit_price, actual.opening_stock),
                      std::tie(expected.seller, expected.product, expected.capacity_offer, expected.planned_output,
                               expected.planning_unit_price, expected.opening_stock));
        }
    }
    for (std::size_t i = 0; i < normal.sellers.size(); ++i) {
        EXPECT_EQ(normal.sellers[i].actual_output, wrong.sellers[i].actual_output);
        EXPECT_EQ(missed.sellers[i].actual_output, correct.sellers[i].actual_output);
        EXPECT_EQ(normal.sellers[i].available_before_procurement, wrong.sellers[i].available_before_procurement);
        EXPECT_EQ(missed.sellers[i].available_before_procurement, correct.sellers[i].available_before_procurement);
    }
    // Planning responds to the opening information only. Economic outcomes below are observations.
    EXPECT_EQ(normal.bakery_plan, missed.bakery_plan);
    EXPECT_EQ(wrong.bakery_plan, correct.bakery_plan);
    EXPECT_LT(correct.bakery_plan.value(), missed.bakery_plan.value());

    const auto record = [](const char* cell, const UpstreamTrial& trial) {
        for (const auto& row : trial.sellers) {
            std::cout << "U1_SELLER," << cell << ',' << row.seller.value() << ',' << row.product.value() << ','
                      << row.capacity_offer.value() << ',' << row.planning_offer.value() << ','
                      << row.planning_unit_price.value() << ',' << row.planned_output.value() << ','
                      << row.actual_output.value() << ',' << row.available_before_procurement.value() << ','
                      << row.sold.value() << '\n';
        }
        const auto& b = trial.budget;
        std::cout << "U1_BUYER," << cell << ',' << trial.bakery_plan.value() << ',' << b.wages.value() << ','
                  << b.materials.value() << ',' << b.tools.value() << ',' << b.purchase_stock.value() << ','
                  << b.reserve.value() << ',' << trial.labor_granted << ',' << trial.labor_used << ','
                  << trial.gross << ',' << trial.net << ',' << trial.tax << ',' << trial.material_batches << ','
                  << trial.material_spending << ',' << trial.bread << ',' << trial.food_fulfilled << '\n';
        for (const auto& [actor, food] : trial.resident_food) {
            std::cout << "U1_FOOD," << cell << ',' << actor.value() << ',' << food.value() << '\n';
        }
    };
    record("normal", normal);
    record("wrong", wrong);
    record("missed", missed);
    record("correct", correct);
}

TEST(UpstreamSupplyObservationTest, RejectsInvalidSupplyNoticesAndNonOpeningTrialCalls) {
    const ConfiguredVillage village;
    const auto& fixture = village.fixture();
    const auto farm = fixture.registry.actorByKey("farm").id;
    const auto& products = fixture.settings.values().products;
    RuntimeGoods goods(fixture.registry, village.goodsSetup(), fixture.product_labels, fixture.opening_cash, fixture.fiscal);
    const auto path = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "validation/village-v1/baseline-v1.json";
    const ConfiguredVillage standard(loadStandardVillage(path, 42));
    const auto& standard_fixture = standard.fixture();
    RuntimeGoods standard_goods(standard_fixture.registry, standard.goodsSetup(), standard_fixture.product_labels,
                                standard_fixture.opening_cash, standard_fixture.fiscal);
    const LocalOpeningSupplyNotice valid{farm, products.wheat, Quantity(0)};
    EXPECT_THROW(village.prepareOpeningSupplyTrial(1, goods, valid), std::invalid_argument);
    goods.beginDay(1);
    EXPECT_NO_THROW(village.prepareOpeningSupplyTrial(1, goods, valid));
    EXPECT_THROW(village.prepareOpeningSupplyTrial(1, goods, (LocalOpeningSupplyNotice{ActorId(999), products.wheat, Quantity(0)})),
                 std::invalid_argument);
    EXPECT_THROW(village.prepareOpeningSupplyTrial(1, goods, (LocalOpeningSupplyNotice{farm, products.bread, Quantity(0)})),
                 std::invalid_argument);
    const auto& rules = fixture.settings.values();
    const auto units_per_batch = rules.recipes.at(rules.producers.at(farm).recipe).units_per_batch;
    const auto capacity = village.wheatCapacity(1).multiply(units_per_batch);
    ASSERT_EQ(capacity, Quantity(4));
    EXPECT_NO_THROW(village.prepareOpeningSupplyTrial(1, goods, (LocalOpeningSupplyNotice{farm, products.wheat, capacity})));
    EXPECT_THROW(village.prepareOpeningSupplyTrial(1, goods, (LocalOpeningSupplyNotice{farm, products.wheat, capacity.add(Quantity(1))})),
                 std::invalid_argument);
    EXPECT_THROW(village.prepareOpeningSupplyTrial(2, goods, valid), std::invalid_argument);
    standard_goods.beginDay(1);
    EXPECT_THROW(standard.prepareOpeningSupplyTrial(1, standard_goods, std::nullopt), std::invalid_argument);
}

} // namespace
} // namespace economy::circulation
