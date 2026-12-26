#include "circulation/configured_village.h"
#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/households.h"
#include "circulation/merchant_handling.h"
#include "system/simulation.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

TEST(HouseholdCirculationTest, MealChoiceCoversNeedAndPreservesUnusedProducts) {
    const ProductId wheat(1), bread(2), wood(3), tool(4);
    const FoodChoiceSettings choice{wheat, bread, Quantity(1), Quantity(2), Money(0), 20};
    const Personality preference({10000, 0, 0, 0, 0, 0, 0});
    const auto wheat_meal = selectMeal({{wheat, Quantity(3)}, {wood, Quantity(5)}, {tool, Quantity(1)}},
        Quantity(2), choice, preference);
    ASSERT_EQ(wheat_meal.size(), 1u);
    EXPECT_EQ(wheat_meal.at(wheat), Quantity(2));
    EXPECT_EQ(selectMeal({{bread, Quantity(1)}}, Quantity(1), choice, preference).at(bread), Quantity(1));
    const auto efficient = selectMeal({{wheat, Quantity(1)}, {bread, Quantity(2)}}, Quantity(3), choice, preference);
    EXPECT_EQ(efficient.at(wheat), Quantity(1));
    EXPECT_EQ(efficient.at(bread), Quantity(1));
}

TEST(HouseholdCirculationTest, MultiProductMealIsAtomicAndDoesNotConsumeOtherGoods) {
    const auto f = fourPersonFixture();
    const auto person = f.registry.actorByKey("p0").id;
    const auto wheat = f.settings.values().products.wheat;
    const auto bread = f.settings.values().products.bread;
    const auto wood = f.settings.values().products.wood;
    auto input = f.goodsSetup();
    input.balances = {{{person, wheat}, Quantity(2)}, {{person, bread}, Quantity(1)}, {{person, wood}, Quantity(1)}};
    bool fail = false;
    SettlementService ledger(f.registry, f.opening_cash, [&](SettlementStage stage) {
        if (fail && stage == SettlementStage::AfterInput) throw std::runtime_error("meal fault");
    }, input, f.fiscal);
    const FoodConsumptionCommand command{CommandId(1), std::string(64, 'a'), ledger.stateVersion(), GameTime(1, 9, 1),
        person, person, {{wheat, Quantity(1)}, {bread, Quantity(1)} }};
    fail = true;
    EXPECT_THROW(ledger.execute(command), std::runtime_error);
    EXPECT_EQ(ledger.goodsBalance(person, wheat), Quantity(2));
    EXPECT_EQ(ledger.goodsBalance(person, bread), Quantity(1));
    EXPECT_FALSE(ledger.result(CommandId(1)));

    fail = false;
    EXPECT_EQ(ledger.execute(command).status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.execute(command).status, SettlementStatus::Succeeded);
    EXPECT_EQ(ledger.goodsBalance(person, wheat), Quantity(1));
    EXPECT_EQ(ledger.goodsBalance(person, bread), Quantity(0));
    EXPECT_EQ(ledger.goodsBalance(person, wood), Quantity(1));
    EXPECT_TRUE(ledger.auditConservation());
}

TEST(HouseholdCirculationTest, WagesFundOneIntentAndMealsSetTomorrowCapacityWithJournalProof) {
    auto fixture = fourPersonFixture();
    const auto actor = [&](const std::string& name) { return fixture.registry.actorByKey(name).id; };
    const auto buyer = actor("p0"), holder = actor("p1"), baker_owner = actor("p2"), shop_owner = actor("p3");
    const auto cheap = actor("merchant"), bakery = actor("bakery");
    const auto staffed = fixture.registry.addBusiness("staffed-store", "営業中店舗", shop_owner, true);
    auto config = fixture.settings.values();
    config.merchants.emplace(staffed, Merchant{4, 6, 2});
    const auto settings = validateSettings(fixture.registry, config);
    const auto wheat = config.products.wheat, bread = config.products.bread, wood = config.products.wood;
    auto goods = fixture.goodsSetup();
    goods.merchant_units_per_labor = merchantHandlingRules(settings);
    goods.balances = {{{holder, wheat}, Quantity(3)}, {{baker_owner, bread}, Quantity(1)},
        {{holder, wood}, Quantity(2)}, {{cheap, wheat}, Quantity(2)}, {{staffed, wheat}, Quantity(2)}};
    auto money = fixture.opening_cash;
    money.emplace(fixture.registry.accountFor(staffed).id, Money(0));
    auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, goods, fixture.product_labels, money, fixture.fiscal);
    std::vector<Person> people;
    std::map<ActorId, LifeState> life;
    for (const auto& [id, coefficient] : settings.values().life) {
        Person person;
        person.id = id;
        person.runtime_goods = runtime;
        person.labor_capacity = 99;
        people.push_back(person);
        life.emplace(id, LifeState::fromSettings(settings, id));
    }
    const std::map<ActorId, std::pair<std::string, std::int64_t>> shops{
        {cheap, {"小麦", 4}}, {staffed, {"小麦", 5}}, {bakery, {"パン", 10}}};
    std::vector<Business> businesses;
    Market market;
    market.bindGoods(runtime);
    market.registerProduct("小麦", 5);
    market.registerProduct("パン", 10);
    for (const auto& [id, listing] : shops) {
        Business b;
        b.id = id;
        b.runtime_goods = runtime;
        b.product = listing.first;
        b.price = listing.second;
        businesses.push_back(b);
    }
    Government government;
    government.id = actor("government");
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actor("lender");
    lender.runtime_goods = runtime;
    std::vector<TradeRoute> routes;
    const auto path = std::filesystem::temp_directory_path() /
        ("households-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    runtime->startJournal(std::make_shared<SettlementJournal>(path), "household-test");
    HouseholdCycle homes{1, "run", std::string(64, 'a'), settings, Money(0), 20, 5,
        {{cheap, wheat, Money(4), 1}, {staffed, wheat, Money(5), 1}}, life};
    EmploymentCycle work{{1, "run", std::string(64, 'a'), {0, 0}, 40,
        {{bakery, {Quantity(1), Quantity(0), Quantity(1), Money(12), Money(12)}},
         {staffed, {Quantity(1), Quantity(1), Quantity(1), Money(6), Money(0)}}},
        {buyer}}, {}};
    const auto previous = [](ActorId business) {
        return OperatingDayState{business, 0, OperatingStatus::Active, OperatingReason::Plan,
                                 Quantity(0), Quantity(0), 0, 0, {}};
    };
    EconomicCycle outcome{1, {{cheap, {previous(cheap), Quantity(2)}},
        {staffed, {previous(staffed), Quantity(2)}}}, {}, {}};
    runtime->beginDay(1);
    auto different_rules = config;
    different_rules.food_units.at(wheat) = 2;
    const auto different_settings = validateSettings(fixture.registry, different_rules);
    auto mismatched = homes;
    mismatched.people.at(holder) = LifeState::fromSettings(different_settings, holder);
    EXPECT_THROW(runtime->validateHouseholdCycle(mismatched, 1,
        {{buyer, Quantity(8)}, {holder, Quantity(8)}, {baker_owner, Quantity(8)}, {shop_owner, Quantity(8)}},
        {cheap, bakery, staffed}), std::invalid_argument);
    EXPECT_EQ(runtime->balance(holder, "小麦"), 3);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&work, nullptr, nullptr, nullptr, nullptr, &homes, &outcome}));
    runtime->journalDayCommitted(1, {});
    const auto& purchase = homes.purchases.at(buyer);
    ASSERT_TRUE(purchase.intent);
    EXPECT_EQ(purchase.orders, 2u);
    EXPECT_EQ(purchase.rejected_orders, std::vector<SettlementReason>{SettlementReason::HandlingLimit});
    EXPECT_EQ(purchase.spending, Money(10));
    EXPECT_EQ(runtime->intent(*purchase.intent).required_purchase, Quantity(2));
    EXPECT_EQ(runtime->intent(*purchase.intent).fulfilled, Quantity(2));
    EXPECT_EQ(runtime->cash(buyer), 1);
    EXPECT_EQ(runtime->balance(holder, "小麦"), 1);
    EXPECT_EQ(runtime->balance(holder, "木材"), 2);
    EXPECT_EQ(runtime->balance(cheap, "小麦"), 2);
    EXPECT_EQ(homes.meals.at(buyer).record.capacity_today, Quantity(8));
    EXPECT_EQ(homes.meals.at(buyer).record.capacity_next_day, Quantity(8));
    EXPECT_EQ(homes.meals.at(shop_owner).record.capacity_today, Quantity(8));
    EXPECT_EQ(homes.meals.at(shop_owner).record.capacity_next_day, Quantity(4));
    EXPECT_EQ(homes.meals.at(shop_owner).record.shortage_days, 1);
    EXPECT_GT(runtime->cash(shop_owner), 0);  // previously unavailable distribution, at phase 11
    ASSERT_TRUE(outcome.result);
    EXPECT_EQ(outcome.result->shortage.at(shop_owner).at(FoodShortfallReason::CashShortage), Quantity(2));
    EXPECT_TRUE(outcome.result->shortage.at(buyer).empty());
    EXPECT_EQ(outcome.result->operations.at(cheap).transition, OperationTransition::WentIdle);
    EXPECT_EQ(outcome.result->operations.at(staffed).activity, Quantity(2));

    JournalReader reader(path);
    RuntimeGoods recovered(fixture.registry, goods, fixture.product_labels, money, fixture.fiscal);
    const auto replay = recovered.recoverJournal(reader, "household-test");
    ASSERT_EQ(replay.last_committed_day, 1u);
    ASSERT_TRUE(replay.last_day_data);
    EXPECT_EQ(replay.last_day_data->life.at(buyer).fulfilled, Quantity(2));
    EXPECT_EQ(replay.last_day_data->life.at(shop_owner).fasting_days, 1);
    EXPECT_EQ(replay.last_day_data->next_labor_capacity.at(shop_owner), Quantity(4));
    ASSERT_TRUE(replay.last_day_data->economy);
    EXPECT_EQ(replay.last_day_data->economy->shortfalls.at(shop_owner).at(FoodShortfallReason::CashShortage), Quantity(2));
    EXPECT_FALSE(replay.last_day_data->economy->operations.at(cheap).active);
    EXPECT_EQ(recovered.balance(holder, "小麦"), 1);
    EXPECT_TRUE(recovered.audit());

    runtime->journalDayStarted(2);
    const auto tracked = std::set<ActorId>{cheap, bakery, staffed};
    const auto& previous_economy = *outcome.result;
    EconomicCycle economy_tomorrow{2, {
        {cheap, {previous_economy.operations.at(cheap), Quantity(2)}},
        {staffed, {previous_economy.operations.at(staffed), Quantity(2)}}}, previous_economy.village, {}};
    EXPECT_NO_THROW(runtime->validateEconomicCycle(economy_tomorrow, 2, tracked));
    auto false_streak = economy_tomorrow;
    ++false_streak.previous_village.consecutive_below_half;
    EXPECT_THROW(runtime->validateEconomicCycle(false_streak, 2, tracked), std::invalid_argument);
    auto false_operations = economy_tomorrow;
    false_operations.businesses.at(cheap).previous.status = OperatingStatus::Active;
    EXPECT_THROW(runtime->validateEconomicCycle(false_operations, 2, tracked), std::invalid_argument);

    HouseholdCycle tomorrow{2, "run", std::string(64, 'a'), settings, Money(0), 20, 5, {}, {}};
    std::map<ActorId, Quantity> capacities;
    for (const auto& [id, meal] : homes.meals) {
        tomorrow.people.emplace(id, meal.next);
        capacities.emplace(id, meal.record.capacity_next_day);
    }
    EXPECT_NO_THROW(runtime->validateHouseholdCycle(tomorrow, 2, capacities, {cheap, bakery, staffed}));
    tomorrow.people.at(shop_owner) = life.at(shop_owner).completeDay({{wheat, Quantity(2)}}).next;
    capacities.at(shop_owner) = Quantity(8);
    EXPECT_THROW(runtime->validateHouseholdCycle(tomorrow, 2, capacities, {cheap, bakery, staffed}),
        std::invalid_argument);
    auto changed_labor = config;
    ++changed_labor.life.at(shop_owner).labor_base;
    const auto changed_settings = validateSettings(fixture.registry, changed_labor);
    HouseholdCycle changed{2, "run", std::string(64, 'a'), changed_settings, Money(0), 20, 5, {}, tomorrow.people};
    changed.people.at(shop_owner) = LifeState::fromSettings(changed_settings, shop_owner).completeDay({}).next;
    capacities.at(shop_owner) = homes.meals.at(shop_owner).record.capacity_next_day;
    EXPECT_THROW(runtime->validateHouseholdCycle(changed, 2, capacities, {cheap, bakery, staffed}),
        std::invalid_argument);
}

TEST(HouseholdCirculationTest, HandlingPartialFillKeepsTheSameIntentAndBuysTheRemainder) {
    auto f = fourPersonFixture();
    const auto person = f.registry.actorByKey("p0").id;
    const auto owner = f.registry.actorByKey("p3").id;
    const auto small = f.registry.actorByKey("merchant").id;
    const auto second = f.registry.addBusiness("extra-shop", "別店舗", owner, true);
    auto config = f.settings.values();
    config.merchants.at(small).units_per_labor = 1;
    config.merchants.emplace(second, Merchant{4, 6, 2});
    const auto settings = validateSettings(f.registry, config);
    const auto wheat = config.products.wheat;
    auto goods = f.goodsSetup();
    goods.balances = {{{small, wheat}, Quantity(2)}, {{second, wheat}, Quantity(3)}};
    goods.merchant_units_per_labor = merchantHandlingRules(settings);
    auto cash = f.opening_cash;
    cash.insert_or_assign(f.registry.accountFor(person).id, Money(10));
    RuntimeGoods runtime(f.registry, goods, f.product_labels, cash, f.fiscal);
    HouseholdCycle cycle{1, "run", std::string(64, 'a'), settings, Money(0), 20, 4,
        {{small, wheat, Money(4), 1}, {second, wheat, Money(5), 1}},
        {{person, LifeState::fromSettings(settings, person)}}};
    runtime.beginDay(1);
    runtime.beginDay();
    ASSERT_TRUE(runtime.startLaborDay({{person, Quantity(8)}, {owner, Quantity(8)}}));
    runtime.openRetailQuotes(cycle);
    ASSERT_TRUE(runtime.ownerWork(small, 1, 3));
    ASSERT_TRUE(runtime.ownerWork(second, 1, 3));
    const auto purchases = runtime.buyHouseholdFood(cycle, person);
    ASSERT_TRUE(purchases.intent);
    EXPECT_EQ(purchases.orders, 2u);
    EXPECT_EQ(purchases.spending, Money(9));
    EXPECT_EQ(purchases.secured, Quantity(2));
    EXPECT_EQ(purchases.capacity_blocked, Quantity(1));
    EXPECT_TRUE(purchases.rejected_orders.empty());
    EXPECT_EQ(runtime.intent(*purchases.intent).target_need, Quantity(2));
    const auto trades = runtime.trades();
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades.front().intent_id, trades.back().intent_id);
    EXPECT_EQ(runtime.balance(person, "小麦"), 2);
    EXPECT_TRUE(runtime.audit());
}

TEST(HouseholdCirculationTest, PreviousMealConstrainsNextDayPaidWorkAndFoodOnlyWhenJobsExist) {
    struct Observation {
        bool fed;
        bool jobs;
        std::int64_t next_capacity;
        std::int64_t assigned;
        std::int64_t gross;
        std::int64_t tax;
        std::int64_t spending;
    };
    const Observation cases[] = {
        {false, false, 4, 0,  0, 0,  0},
        {true,  false, 8, 0,  0, 0,  0},
        {false, true,  4, 4,  8, 0, 0},
        {true,  true,  8, 8, 16, 1, 9},
    };
    for (const auto& test : cases) {
        SCOPED_TRACE(testing::Message() << "fed=" << test.fed << " jobs=" << test.jobs);
        ConfiguredVillage village(Money(0));
        const auto& fixture = village.fixture();
        const auto worker = fixture.registry.actorByKey("p1").id;
        const auto employer = fixture.registry.actorByKey("farm").id;
        const auto shop = fixture.registry.actorByKey("merchant").id;
        const auto bread = fixture.settings.values().products.bread;
        auto initial = village.goodsSetup();
        initial.balances.emplace(std::make_pair(shop, bread), Quantity(1));
        initial.book_values.emplace(std::make_pair(shop, bread), Money(9));
        // This is the only difference between the two meal treatments.
        if (test.fed) initial.balances.emplace(std::make_pair(worker, bread), Quantity(1));
        auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, std::move(initial), fixture.product_labels,
                                                     fixture.opening_cash, fixture.fiscal);
        std::vector<Person> people;
        std::vector<Business> businesses;
        Government government;
        LoanProvider lender;
        Market market;
        std::vector<TradeRoute> routes;
        village.initialize(people, businesses, government, lender, market);
        village.install(*runtime);
        market.bindGoods(runtime);
        for (auto& person : people) person.runtime_goods = runtime;
        for (auto& business : businesses) business.runtime_goods = runtime;
        government.runtime_goods = lender.runtime_goods = runtime;

        for (std::uint64_t day = 1; day <= 2; ++day) {
            SCOPED_TRACE(day);
            runtime->beginDay(day);
            auto stages = village.prepare(day, *runtime);
            auto& employment = stages.employment.plan;
            // No competing paid jobs or other capacity/output differences.
            employment.businesses.clear();
            employment.looking_for_work.clear();
            employment.allowed_employers.clear();
            stages.primary.plans.clear();
            stages.procurement.plans.clear();
            stages.processing.plans.clear();
            if (day == 2) {
                ASSERT_EQ(runtime->cash(worker), 0);
                ASSERT_EQ(runtime->cash(employer), 100);
                ASSERT_EQ(runtime->balance(worker, "パン"), 0);
                ASSERT_EQ(runtime->balance(shop, "パン"), 1);
                ASSERT_EQ(stages.households.retail.size(), 1u);
                // The quote must be the price actually committed at the
                // previous closing, not a post-checkpoint override.
                ASSERT_EQ(stages.households.retail.front().price, Money(9));
                // The shop owner works one unpaid slot in all four cases.
                employment.businesses.emplace(shop, EmploymentTarget{Quantity(1), Quantity(1), Quantity(1),
                                                                      Money(2), Money(0)});
                if (test.jobs) {
                    employment.businesses.emplace(employer, EmploymentTarget{Quantity(8), Quantity(0), Quantity(8),
                                                                             Money(2), Money(16)});
                    employment.looking_for_work.insert(worker);
                    employment.allowed_employers.emplace(worker, std::set<ActorId>{employer});
                }
            }
            auto pipeline = stages.stages();
            pipeline.funding = [] {};       // no emergency loan in the paired comparison
            pipeline.distribution = [] {};  // no after-wage income from a distribution
            ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                                    std::move(pipeline)));
            ASSERT_TRUE(stages.employment.finished);
            const auto& employment_day = *stages.employment.finished;
            const auto& worker_day = employment_day.people.at(worker);
            const auto& meal = stages.households.meals.at(worker).record;
            if (day == 1) {
                EXPECT_EQ(worker_day.capacity, Quantity(8));
                EXPECT_EQ(worker_day.assigned, Quantity(0));
                EXPECT_EQ(meal.capacity_today, Quantity(8));
                EXPECT_EQ(meal.fulfilled, Quantity(test.fed ? 2 : 0));
                EXPECT_EQ(meal.capacity_next_day, Quantity(test.next_capacity));
                EXPECT_EQ(stages.households.purchases.at(worker).spending, Money(0));
            } else {
                EXPECT_EQ(worker_day.capacity, Quantity(test.next_capacity));
                EXPECT_EQ(runtime->ledger().laborCapacity(worker, day), Quantity(test.next_capacity));
                EXPECT_EQ(worker_day.assigned, Quantity(test.assigned));
                if (test.jobs) {
                    const auto& employer_day = employment_day.employers.at(employer);
                    EXPECT_EQ(employer_day.gross_payroll, Money(test.gross));
                    EXPECT_EQ(employer_day.unfilled_jobs, Quantity(8 - test.assigned));
                    EXPECT_EQ(employer_day.unfunded_jobs, Quantity(0));
                }
                Money gross(0), tax(0);
                for (const auto& entry : runtime->incomeHistory()) {
                    if (entry.recipient != worker || entry.kind != IncomeKind::Wage) continue;
                    EXPECT_EQ(entry.time.day, 2u);
                    EXPECT_EQ(entry.time.phase, 3u);
                    EXPECT_EQ(entry.payer, employer);
                    gross = gross.add(entry.gross);
                    tax = tax.add(entry.tax);
                }
                EXPECT_EQ(gross, Money(test.gross));
                EXPECT_EQ(tax, Money(test.tax));
                EXPECT_EQ(stages.households.purchases.at(worker).spending, Money(test.spending));
                EXPECT_EQ(meal.fulfilled, Quantity(test.spending ? 2 : 0));
                EXPECT_EQ(runtime->cash(worker), test.gross - test.tax - test.spending);
                EXPECT_EQ(runtime->cash(employer), 100 - test.gross);
                EXPECT_EQ(runtime->balance(shop, "パン"), test.spending ? 0 : 1);
                const auto trades = runtime->trades();
                ASSERT_EQ(trades.size(), test.spending ? 1u : 0u);
                if (test.spending) {
                    EXPECT_EQ(trades.front().buyer, worker);
                    EXPECT_EQ(trades.front().seller, shop);
                    EXPECT_EQ(trades.front().time.phase, 8u);
                    EXPECT_EQ(trades.front().amount, Money(9));
                }
            }
            village.close(stages, *runtime, market);
            runtime->commitDay(day);
            EXPECT_EQ(runtime->ledger().lastCommittedDay(), day);
            const auto committed = runtime->ledger().lastCommittedLife(worker);
            ASSERT_TRUE(committed);
            EXPECT_EQ(committed->next_capacity, meal.capacity_next_day);
            EXPECT_EQ(committed->fulfilled, meal.fulfilled);
            EXPECT_TRUE(runtime->audit());
            EXPECT_TRUE(runtime->loans().empty());
        }
    }
}


TEST(HouseholdCirculationTest, SeparatesQuotedFoodCostFromSpendingInCommittedDay) {
    struct Cell {
        const char* name;
        bool funded;
        bool listed;
        bool stocked;
        bool staffed;
        bool observe;
    };
    const Cell cells[] = {{"normal", true, true, true, true, true},
        {"stock", true, true, false, true, true},
        {"cash", false, true, true, true, true},
        {"stock-and-cash", false, true, false, true, true},
        {"no-capacity", true, true, true, false, true},
        {"no-price", true, false, true, true, true},
        {"observation-off", true, true, true, true, false}};
    std::string normal_journal;
    for (const auto& cell : cells) {
        SCOPED_TRACE(cell.name);
        ConfiguredVillage village(Money(10));
        const auto& fixture = village.fixture();
        const auto buyer = fixture.registry.actorByKey("p0").id;
        const auto shop = fixture.registry.actorByKey("merchant").id;
        const auto govt = fixture.registry.actorByKey("government").id;
        const auto bread = fixture.settings.values().products.bread;
        auto goods = village.goodsSetup();
        for (const auto& [resident, values] : fixture.settings.values().life) {
            if (resident != buyer) goods.balances.emplace(std::make_pair(resident, bread), Quantity(1));
        }
        if (cell.stocked) goods.balances.emplace(std::make_pair(shop, bread), Quantity(1));
        auto cash = fixture.opening_cash;
        const auto account = [&](ActorId actor) { return fixture.registry.accountFor(actor).id; };
        if (!cell.funded) {
            cash.at(account(buyer)) = Money(7);
            cash.at(account(govt)) = cash.at(account(govt)).add(Money(3));
        }
        auto runtime = std::make_shared<RuntimeGoods>(fixture.registry, std::move(goods), fixture.product_labels,
                                                     cash, fixture.fiscal);
        std::vector<Person> people;
        std::vector<Business> businesses;
        Government government;
        LoanProvider lender;
        Market market;
        std::vector<TradeRoute> routes;
        village.initialize(people, businesses, government, lender, market);
        village.install(*runtime);
        government.daily_budget = 0;
        market.bindGoods(runtime);
        for (auto& person : people) person.runtime_goods = runtime;
        for (auto& business : businesses) business.runtime_goods = runtime;
        government.runtime_goods = lender.runtime_goods = runtime;
        const auto path = std::filesystem::temp_directory_path() /
            ("food-budget-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
        } cleanup{path};
        runtime->startJournal(std::make_shared<SettlementJournal>(path), "food-budget-test");

        ASSERT_EQ(runtime->totalCash(), fixture.cash_total.value());
        ASSERT_EQ(runtime->balance(buyer, "パン"), 0);
        runtime->beginDay(1);
        auto stages = village.prepare(1, *runtime);
        stages.households.observe_food_budget = cell.observe;
        ASSERT_EQ(stages.households.retail.size(), 1u);
        EXPECT_EQ(stages.households.retail.front().price, Money(8));
        const auto retail = stages.households.retail;
        if (!cell.listed) stages.households.retail.clear();
        auto& employment = stages.employment.plan;
        employment.businesses.clear();
        employment.looking_for_work.clear();
        employment.allowed_employers.clear();
        if (cell.staffed) {
            employment.businesses.emplace(shop, EmploymentTarget{Quantity(1), Quantity(1), Quantity(1),
                                                                  Money(2), Money(0)});
        }
        stages.primary.plans.clear();
        stages.procurement.plans.clear();
        stages.processing.plans.clear();
        // Keep wholesale price quotes; omit automatic restocking and its retail publication.
        stages.restock.merchants.clear();
        auto pipeline = stages.stages();
        pipeline.funding = [] {};
        pipeline.distribution = [] {};
        ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
        if (!cell.listed) {
            // Publish after the shopping phase; the next-day book still requires
            // a lawful listing for today's store when the day is committed.
            stages.households.retail = retail;
            runtime->openRetailQuotes(stages.households);
        }
        village.close(stages, *runtime, market);
        runtime->commitDay(1);
        ASSERT_EQ(runtime->ledger().lastCommittedDay(), 1u);
        ASSERT_TRUE(runtime->audit());
        EXPECT_EQ(runtime->totalCash(), fixture.cash_total.value());
        EXPECT_TRUE(runtime->incomeHistory().empty());
        EXPECT_TRUE(runtime->ledger().spendingHistory().empty());
        EXPECT_TRUE(runtime->loans().empty());
        const auto& observation = stages.households.purchases.at(buyer);
        const auto purchased = cell.funded && cell.listed && cell.stocked && cell.staffed;
        EXPECT_EQ(observation.spending, Money(purchased ? 8 : 0));
        EXPECT_EQ(observation.secured, Quantity(purchased ? 2 : 0));
        const auto meal = runtime->ledger().lastCommittedLife(buyer);
        ASSERT_TRUE(meal);
        EXPECT_EQ(meal->fulfilled, observation.secured);
        const auto trades = runtime->trades();
        ASSERT_EQ(trades.size(), purchased ? 1u : 0u);
        if (purchased) {
            EXPECT_EQ(trades.front().time.phase, 8u);
            EXPECT_EQ(trades.front().buyer, buyer);
            EXPECT_EQ(trades.front().seller, shop);
            EXPECT_EQ(trades.front().amount, observation.spending);
        }
        if (cell.observe) {
            ASSERT_TRUE(observation.budget_observation);
            const auto& budget = *observation.budget_observation;
            EXPECT_EQ(budget.need_to_buy, Quantity(2));
            EXPECT_EQ(budget.opening_cash, Money(cell.funded ? 10 : 7));
            EXPECT_EQ(budget.reference_cost, cell.listed ? std::make_optional(Money(8)) : std::nullopt);
            EXPECT_EQ(budget.has_priced_offer, cell.listed);
            EXPECT_EQ(budget.has_stock, cell.listed && cell.stocked);
            EXPECT_EQ(budget.has_seller_capacity, cell.listed && cell.staffed);
            const auto& from_reserve = stages.households.purchases.at(fixture.registry.actorByKey("p1").id);
            ASSERT_TRUE(from_reserve.budget_observation);
            EXPECT_EQ(from_reserve.budget_observation->need_to_buy, Quantity(0));
            EXPECT_EQ(from_reserve.budget_observation->reference_cost, std::make_optional(Money(0)));
            std::cout << "FOOD_BUDGET," << cell.name << ',' << budget.need_to_buy.value() << ','
                      << (budget.reference_cost ? std::to_string(budget.reference_cost->value()) : "null") << ','
                      << budget.opening_cash.value() << ',' << budget.has_stock << ',' << budget.has_seller_capacity
                      << ',' << observation.spending.value() << ',' << observation.secured.value() << '\n';
        } else {
            EXPECT_FALSE(observation.budget_observation);
        }
        std::ifstream replay(path, std::ios::binary);
        const std::string frames{std::istreambuf_iterator<char>(replay), std::istreambuf_iterator<char>()};
        ASSERT_FALSE(frames.empty());
        if (cell.name == std::string_view("normal")) normal_journal = frames;
        if (!cell.observe) {
            EXPECT_EQ(frames, normal_journal);
        }
    }
}

} // namespace
