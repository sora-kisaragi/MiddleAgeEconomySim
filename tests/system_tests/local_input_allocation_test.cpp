#include "circulation/configured_village.h"

#include <array>
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <iterator>

namespace economy::circulation {
namespace {

constexpr auto second_bakery = "bakery-b";

FourPersonFixture allocationFixture() {
    auto fixture = fourPersonFixture();
    const auto id = [&](const char* key) { return fixture.registry.actorByKey(key).id; };
    const auto other = fixture.registry.addBusiness(second_bakery, "製パンB", id("p3"), false);
    auto config = fixture.settings.values();
    for (auto& [person, life] : config.life) life.labor_base = 128;
    auto& farm = config.producers.at(id("farm"));
    farm.max_daily_batches = 49;
    farm.max_slots = 98;
    auto& forest = config.producers.at(id("forest"));
    forest.max_daily_batches = 25;
    forest.max_slots = 50;
    auto& bakery = config.producers.at(id("bakery"));
    bakery.max_daily_batches = 24;
    bakery.max_slots = 48;
    auto second = bakery;
    second.max_daily_batches = 26;
    second.max_slots = 52;
    config.producers.emplace(other, second);
    fixture.settings = validateSettings(fixture.registry, config);
    fixture.quotes.emplace("bread-wholesale-b",
        FixtureQuote{other, config.products.bread, TradeChannel::Wholesale, Money(5), {}});
    fixture.opening_cash.emplace(fixture.registry.accountFor(other).id, Money(2000));
    for (const auto key : {"farm", "forest", "bakery", "merchant"}) {
        fixture.opening_cash.at(fixture.registry.accountFor(id(key)).id) = Money(2000);
    }
    fixture.cash_total = Money(10000);
    return fixture;
}

struct TrialReading {
    std::array<std::int64_t, 2> plan{}, payroll{}, labor{}, bought{}, wood{}, paid{}, consumed{}, bread{}, unfilled{};
    std::vector<ActorId> buyer_order;
    std::string journal;
    std::int64_t farm_stock = 0, farm_income = 0, wood_stock = 0;
};

enum class InputCell { Default, Off, Reverse, Units, Batches };

void observeDay(InputCell cell, TrialReading& output) {
    ConfiguredVillage village(allocationFixture());
    const auto& fixture = village.fixture();
    const auto id = [&](const char* key) { return fixture.registry.actorByKey(key).id; };
    const auto farm = id("farm"), forest = id("forest"), a = id("bakery"), b = id(second_bakery);
    const auto& p = fixture.settings.values().products;
    const std::array<ActorId, 2> buyers{a, b};
    LocalOrderTrial trial;
    trial.reverse_input_buyers = cell == InputCell::Reverse;
    if (cell == InputCell::Units || cell == InputCell::Batches) {
        const bool whole = cell == InputCell::Batches;
        trial.input_limits = LocalPrimaryInputLimits{farm, p.wheat,
            {{a, Quantity(whole ? 48 : 47)}, {b, Quantity(whole ? 50 : 51)}}};
    }
    const auto runtime = cell == InputCell::Default
        ? std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                         fixture.opening_cash, fixture.fiscal)
        : std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                         fixture.opening_cash, fixture.fiscal, trial);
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
        ("u2-input-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    struct Cleanup {
        std::filesystem::path path;
        std::filesystem::path reader_path;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove(path, error);
            std::filesystem::remove(reader_path, error);
        }
    } cleanup{path, path.string() + ".reader"};
    if (trial.active()) {
        EXPECT_THROW(runtime->startJournal(nullptr, "village-fixture"), std::invalid_argument);
        { SettlementJournal header(cleanup.reader_path); }
        JournalReader reader(cleanup.reader_path);
        EXPECT_THROW(runtime->recoverJournal(reader, "village-fixture"), std::invalid_argument);
    } else {
        runtime->startJournal(std::make_shared<SettlementJournal>(path), "input-allocation-local");
    }
    const auto cash_before = runtime->totalCash();
    ASSERT_EQ(cash_before, fixture.cash_total.value());
    ASSERT_TRUE(runtime->audit());
    runtime->beginDay(1);
    auto day = village.prepare(1, *runtime, true);
    // The search budget counts inspected labor units, not job offers.
    day.employment.plan.search_limit = 256;
    day.employment.plan.allowed_employers = {
        {id("p0"), {forest, id("merchant")}}, {id("p1"), {farm}},
        {id("p2"), {b}}, {id("p3"), {a}}};
    for (std::size_t i = 0; i < buyers.size(); ++i) {
        output.plan[i] = day.procurement.plans.at(buyers[i]).operation.planned_batches.value();
    }
    auto stages = day.stages();
    stages.funding = [&] { village.fund(1, *runtime, lender); };
    stages.distribution = [&] { village.distribute(1, *runtime); };
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(stages)));
    village.close(day, *runtime, market);
    runtime->commitDay(1);
    const auto& ledger = runtime->ledger();
    ASSERT_EQ(ledger.lastCommittedDay(), 1U);
    ASSERT_TRUE(runtime->audit());
    EXPECT_EQ(runtime->totalCash(), cash_before);
    EXPECT_TRUE(ledger.loans().empty());
    EXPECT_TRUE(ledger.loanHistory().empty());
    ASSERT_TRUE(day.procurement.supply_observation->procurement_completed);
    ASSERT_TRUE(day.employment.finished);
    ASSERT_EQ(day.procurement.supply_observation->sellers.size(), 2U);
    for (const auto& row : day.procurement.supply_observation->sellers) {
        EXPECT_EQ(row.opening_stock.value(), 0);
        const auto expected = row.seller == farm ? 98 : 50;
        EXPECT_EQ(row.actual_output.value(), expected);
        EXPECT_EQ(row.available_before_procurement.value(), expected);
    }
    for (const auto& trade : runtime->trades()) {
        if (trade.time.phase != 5) continue;
        const auto buyer = std::find(buyers.begin(), buyers.end(), trade.buyer);
        ASSERT_NE(buyer, buyers.end());
        const auto i = static_cast<std::size_t>(buyer - buyers.begin());
        if (trade.seller == farm && trade.product == p.wheat) {
            if (output.bought[i] == 0) output.buyer_order.push_back(trade.buyer);
            output.bought[i] += trade.quantity.value();
            output.farm_income += trade.amount.value();
            EXPECT_EQ(trade.amount, Money(2).multiply(trade.quantity.value()));
        } else {
            EXPECT_EQ(trade.seller, forest);
            EXPECT_EQ(trade.product, p.wood);
            output.wood[i] += trade.quantity.value();
            EXPECT_EQ(trade.amount.value(), trade.quantity.value());
        }
        output.paid[i] += trade.amount.value();
    }
    output.farm_stock = ledger.goodsBalance(farm, p.wheat).value();
    output.wood_stock = ledger.goodsBalance(forest, p.wood).value();
    for (std::size_t i = 0; i < buyers.size(); ++i) {
        const auto buyer = buyers[i];
        const auto& employment = day.employment.finished->employers.at(buyer);
        output.labor[i] = employment.assigned.value();
        output.payroll[i] = employment.gross_payroll.value();
        const auto& procured = day.procurement.results.at(buyer);
        const auto& produced = day.processing.produced.at(buyer);
        output.bread[i] = produced.output.value();
        output.unfilled[i] = output.plan[i] - produced.batches.value();
        for (const auto& record : ledger.goodsHistory()) {
            if (record.time.phase == 6 && record.actor_id == buyer && record.product_id == p.wheat &&
                record.kind == GoodsEntryKind::Input) output.consumed[i] += record.quantity.value();
        }
        EXPECT_EQ(procured.batches_with_labor.value(), output.plan[i]);
        EXPECT_EQ(procured.batches_with_materials, produced.batches);
        EXPECT_EQ(procured.material_spending.value(), output.paid[i]);
        EXPECT_EQ(output.consumed[i], produced.batches.value() * 2);
        EXPECT_EQ(output.bought[i], output.consumed[i] + ledger.goodsBalance(buyer, p.wheat).value());
        EXPECT_EQ(output.wood[i], produced.batches.value() + ledger.goodsBalance(buyer, p.wood).value());
    }
    EXPECT_EQ(output.farm_stock + output.bought[0] + output.bought[1], 98);
    EXPECT_EQ(output.wood_stock + output.wood[0] + output.wood[1], 50);
    if (!trial.active()) {
        std::ifstream file(path, std::ios::binary);
        output.journal.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        ASSERT_FALSE(output.journal.empty());
    }
}

TEST(LocalInputAllocationTest, RunsFourCommittedCellsAndIsolatesInputBuyerOrderAndLimits) {
    TrialReading ordinary, off, reverse, units, batches;
    ASSERT_NO_FATAL_FAILURE(observeDay(InputCell::Default, ordinary));
    ASSERT_NO_FATAL_FAILURE(observeDay(InputCell::Off, off));
    ASSERT_NO_FATAL_FAILURE(observeDay(InputCell::Reverse, reverse));
    ASSERT_NO_FATAL_FAILURE(observeDay(InputCell::Units, units));
    ASSERT_NO_FATAL_FAILURE(observeDay(InputCell::Batches, batches));
    EXPECT_EQ(ordinary.journal, off.journal);
    ASSERT_EQ(ordinary.buyer_order.size(), 2U);
    EXPECT_EQ(reverse.buyer_order, (std::vector<ActorId>{ordinary.buyer_order[1], ordinary.buyer_order[0]}));
    EXPECT_EQ(units.buyer_order, ordinary.buyer_order);
    EXPECT_EQ(batches.buyer_order, ordinary.buyer_order);
    for (const auto* trial : {&ordinary, &off, &reverse, &units, &batches}) {
        EXPECT_EQ(trial->plan, (std::array<std::int64_t, 2>{24, 26}));
        EXPECT_EQ(trial->labor, (std::array<std::int64_t, 2>{48, 52}));
        EXPECT_EQ(trial->payroll, ordinary.payroll);
        EXPECT_LE(trial->bread[0] + trial->bread[1], 98);
    }
    // The economic predictions are recorded separately from correctness checks.
    EXPECT_LE(units.bought[0], 47);
    EXPECT_LE(units.bought[1], 51);
    EXPECT_LE(batches.bought[0], 48);
    EXPECT_LE(batches.bought[1], 50);
    const auto log = [](const char* name, const TrialReading& row) {
        for (std::size_t i = 0; i < row.bread.size(); ++i) {
            std::cout << "U2_BUYER," << name << ',' << i << ',' << row.plan[i] << ',' << row.labor[i] << ','
                      << row.payroll[i] << ',' << row.bought[i] << ',' << row.wood[i] << ',' << row.paid[i]
                      << ',' << row.consumed[i] << ',' << row.bread[i] << ',' << row.unfilled[i] << '\n';
        }
        std::cout << "U2_SELLER," << name << ',' << row.farm_stock << ',' << row.farm_income << ','
                  << row.wood_stock << '\n';
    };
    log("ordinary", ordinary);
    log("reverse", reverse);
    log("units", units);
    log("batches", batches);
}

TEST(LocalInputAllocationTest, RejectsInvalidPartiesProductAndLaterDay) {
    const ConfiguredVillage village(allocationFixture());
    const auto& f = village.fixture();
    const auto farm = f.registry.actorByKey("farm").id;
    const auto forest = f.registry.actorByKey("forest").id;
    const auto buyer = f.registry.actorByKey("bakery").id;
    const auto other = f.registry.actorByKey(second_bakery).id;
    const auto& products = f.settings.values().products;
    const std::set<ActorId> participants{farm, forest, buyer, other, f.registry.actorByKey("merchant").id};
    const auto setup = [&](ActorId seller, ProductId product, ActorId purchasing, std::uint64_t day) {
        LocalOrderTrial trial;
        trial.input_limits = LocalPrimaryInputLimits{seller, product, {{purchasing, Quantity(4)}}};
        RuntimeGoods runtime(f.registry, village.goodsSetup(), f.product_labels, f.opening_cash, f.fiscal, trial);
        auto stages = village.prepare(1, runtime);
        stages.procurement.day = day;
        for (auto& [actor, plan] : stages.procurement.plans) plan.operation.day = day;
        runtime.validateProcurementCycle(stages.procurement, day, participants);
    };
    EXPECT_NO_THROW(setup(farm, products.wheat, buyer, 1));
    EXPECT_THROW(setup(ActorId(999), products.wheat, buyer, 1), std::invalid_argument);
    EXPECT_THROW(setup(farm, products.bread, buyer, 1), std::invalid_argument);
    EXPECT_THROW(setup(farm, products.wheat, forest, 1), std::invalid_argument);
    EXPECT_THROW(setup(farm, products.wheat, ActorId(999), 1), std::invalid_argument);
    EXPECT_THROW(setup(farm, products.wheat, buyer, 2), std::invalid_argument);
    LocalOrderTrial reverse;
    reverse.reverse_input_buyers = true;
    RuntimeGoods unconfigured(f.registry, village.goodsSetup(), f.product_labels, f.opening_cash, f.fiscal, reverse);
    const auto stages = village.prepare(1, unconfigured);
    EXPECT_THROW(unconfigured.validateProcurementCycle(stages.procurement, 1, participants), std::invalid_argument);
    EXPECT_THROW(unconfigured.decisionOrder(5, {buyer, other}), std::invalid_argument);
}

} // namespace
} // namespace economy::circulation
