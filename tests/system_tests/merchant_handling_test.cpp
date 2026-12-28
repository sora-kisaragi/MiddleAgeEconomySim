#include "circulation/configured_village.h"
#include "circulation/employment.h"
#include "circulation/fixture.h"
#include "circulation/merchant_handling.h"
#include "core/settlement_service.h"
#include "system/simulation.h"

#include <array>
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <initializer_list>
#include <iterator>
#include <optional>

using namespace economy;

namespace {

struct Shops {
    ActorRegistry actors = ActorRegistry::fromSpecs({
        {"merchant", "商人", ActorKind::Person}, {"buyer", "買い手", ActorKind::Person},
        {"farmer", "農場主", ActorKind::Person}, {"farm", "農場", ActorKind::Business, "farmer"},
        {"shop", "商店", ActorKind::Business, "merchant", true}, {"other", "別店舗", ActorKind::Business, "merchant", true},
        {"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}}, 42);
    ActorId owner = id("merchant"), buyer = id("buyer"), farm = id("farm"), shop = id("shop"), other = id("other");
    ActorId government = id("government");
    ProductId wheat{1}, bread{2};
    std::uint64_t number = 0;
    std::optional<SettlementStage> fail;
    SettlementService ledger{actors, openingCash(), [&](SettlementStage s) {
        if (fail == s) throw std::runtime_error("injected commercial settlement fault");
    }, openingGoods()};
    Quote wheat_in = ledger.publishQuote(farm, wheat, Money(5), 1, 1, TradeChannel::Wholesale);
    Quote wheat_out = ledger.publishQuote(shop, wheat, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(shop));
    Quote bread_out = ledger.publishQuote(shop, bread, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(shop));
    Quote other_out = ledger.publishQuote(other, bread, Money(7), 1, 1, TradeChannel::Retail, actors.storeFor(other));

    ActorId id(const std::string& key) const { return actors.actorByKey(key).id; }

    GoodsSetup openingGoods() const {
        GoodsSetup data;
        data.products = {wheat, bread};
        data.balances = {{{farm, wheat}, Quantity(8)}, {{shop, bread}, Quantity(5)}, {{other, bread}, Quantity(5)}};
        data.merchant_units_per_labor = {{shop, Quantity(4)}, {other, Quantity(4)}};
        return data;
    }

    std::map<AccountId, Money> openingCash() const {
        return {{actors.accountFor(shop).id, Money(100)}, {actors.accountFor(other).id, Money(20)},
                {actors.accountFor(buyer).id, Money(100)}};
    }

    std::string hash() const { return std::string(64, 'a'); }
    GameTime time(unsigned phase) const { return GameTime(1, phase, number); }

    void staff(Quantity capacity) {
        ++number;
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(number), hash(), ledger.stateVersion(), time(1),
            government, {}, LaborDayAction::Advance, {}}).status, SettlementStatus::Succeeded);
        ++number;
        ASSERT_EQ(ledger.execute(LaborDayCommand{CommandId(number), hash(), ledger.stateVersion(), time(1),
            government, {}, LaborDayAction::SetCapacity, {{owner, capacity}}}).status, SettlementStatus::Succeeded);
        if (capacity.value()) {
            ++number;
            ASSERT_EQ(ledger.execute(EmploymentCommand{CommandId(number), hash(), ledger.stateVersion(), time(3),
                shop, owner, owner, capacity, Money(10)}).status, SettlementStatus::Succeeded);
        }
    }

    TradeCommand order(ActorId actor, Quote quote, unsigned phase, Quantity units, bool partial = false) {
        ++number;
        const auto controller = actor == buyer ? buyer : owner;
        return {CommandId(number), hash(), ledger.stateVersion(), time(phase), actor, controller,
            quote.id, quote.price_version, units, quote.unit_price.multiply(units.value()), partial};
    }
};

TEST(MerchantHandlingTest, OneLaborForFourMovementsAndOpeningListingsDoNotConsumeIt) {
    Shops shops;
    shops.staff(Quantity(1));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(4));
    const auto restock = shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(4)));
    ASSERT_EQ(restock.status, SettlementStatus::Succeeded);
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->handled, Quantity(4));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->labor_used, Quantity(1));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(0));
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.wheat_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.bread_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.execute(shops.order(shops.buyer, shops.other_out, 8, Quantity(1))).reason,
              SettlementReason::HandlingLimit);
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(4));
    EXPECT_EQ(shops.ledger.goodsBalance(shops.other, shops.bread), Quantity(5));
    EXPECT_TRUE(shops.ledger.auditConservation());
}

TEST(MerchantHandlingTest, WholeAndSplitTradesHaveIdenticalLaborAndTwoUnitsSupportFourInAndOut) {
    for (const bool split : {false, true}) {
        SCOPED_TRACE(split);
        Shops shops;
        shops.staff(Quantity(2));
        if (split) {
            for (int n = 0; n < 4; ++n) {
                ASSERT_EQ(shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(1))).status,
                          SettlementStatus::Succeeded);
            }
        } else {
            ASSERT_EQ(shops.ledger.execute(shops.order(shops.shop, shops.wheat_in, 7, Quantity(4))).status,
                      SettlementStatus::Succeeded);
        }
        // Different products and all quotes share the actor's remaining room.
        for (const auto& quote : {shops.wheat_out, shops.bread_out}) {
            ASSERT_EQ(shops.ledger.execute(shops.order(shops.buyer, quote, 8, Quantity(2))).status,
                      SettlementStatus::Succeeded);
        }
        const auto state = shops.ledger.merchantHandling(shops.shop, 1);
        EXPECT_EQ(state->handled, Quantity(8));
        EXPECT_EQ(state->labor_used, Quantity(2));
        EXPECT_EQ(state->remaining, Quantity(0));
        EXPECT_EQ(shops.ledger.goodsBalance(shops.buyer, shops.wheat), Quantity(2));
        EXPECT_EQ(shops.ledger.goodsBalance(shops.buyer, shops.bread), Quantity(2));
        EXPECT_EQ(shops.ledger.balance(shops.actors.accountFor(shops.shop).id), Money(98));
        EXPECT_TRUE(shops.ledger.auditConservation());
    }
}

TEST(MerchantHandlingTest, FailedTradeLeavesAllFourAssetsIntactAndPartialFillIsLimitedByHandling) {
    Shops shops;
    shops.staff(Quantity(1));
    const auto order = shops.order(shops.shop, shops.wheat_in, 7, Quantity(7), true);
    const auto version = shops.ledger.stateVersion();
    shops.fail = SettlementStage::AfterDebit;
    EXPECT_THROW(shops.ledger.execute(order), std::runtime_error);
    EXPECT_EQ(shops.ledger.stateVersion(), version);
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->remaining, Quantity(4));
    EXPECT_EQ(shops.ledger.availableLabor(shops.shop), Quantity(1));
    EXPECT_EQ(shops.ledger.balance(shops.actors.accountFor(shops.shop).id), Money(90));
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(0));
    EXPECT_FALSE(shops.ledger.result(order.command_id));

    shops.fail.reset();
    const auto fill = shops.ledger.execute(order);
    EXPECT_EQ(fill.status, SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(fill.reason, SettlementReason::HandlingLimit);
    EXPECT_EQ(fill.filled_quantity, Quantity(4));
    EXPECT_EQ(fill.amount, Money(20));
    EXPECT_EQ(shops.ledger.execute(order).status, SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(shops.ledger.goodsBalance(shops.shop, shops.wheat), Quantity(4));
    EXPECT_EQ(shops.ledger.merchantHandling(shops.shop, 1)->labor_used, Quantity(1));
    EXPECT_TRUE(shops.ledger.auditConservation());
}

TEST(MerchantHandlingTest, ConfiguredDayReservesRoomForSalesWhenRestocking) {
    const auto fixture = economy::circulation::fourPersonFixture();
    const auto& registry = fixture.registry;
    const auto actor = [&](const std::string& key) { return registry.actorByKey(key).id; };
    const auto farm = actor("farm"), merchant = actor("merchant");
    const auto wheat = fixture.settings.values().products.wheat;
    auto opening = fixture.goodsSetup();
    opening.merchant_units_per_labor = economy::circulation::merchantHandlingRules(fixture.settings);
    opening.balances.emplace(std::make_pair(farm, wheat), Quantity(4));
    auto cash = fixture.opening_cash;
    for (const auto& [person, life] : fixture.settings.values().life) {
        cash.insert_or_assign(registry.accountFor(person).id, Money(20));
    }
    auto runtime = std::make_shared<RuntimeGoods>(registry, opening, fixture.product_labels, cash, fixture.fiscal);
    std::vector<Person> people;
    for (const auto& [id, life] : fixture.settings.values().life) {
        Person person;
        person.id = id;
        person.labor_capacity = fixture.settings.firstCapacity(id).value();
        person.runtime_goods = runtime;
        people.push_back(person);
    }
    std::vector<Business> businesses;
    for (auto id : {farm, merchant}) {
        Business business;
        business.id = id;
        business.product = "小麦";
        business.price = 10;
        business.runtime_goods = runtime;
        businesses.push_back(business);
    }
    Government government;
    government.id = actor("government");
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actor("lender");
    lender.runtime_goods = runtime;
    Market market;
    market.bindGoods(runtime);
    market.registerProduct("小麦", 10);
    std::vector<TradeRoute> routes;
    economy::circulation::EmploymentCycle employment{{1, "run", std::string(64, 'a'), {0, 0}, 20,
        {{merchant, {Quantity(2), Quantity(0), Quantity(2), Money(6), Money(12)}}}, {actor("p1")}}, {}};
    const MerchantProductFacts product{wheat, Quantity(4), {}, Quantity(0), Money(0), {}, Money(5),
        {Money(1), Money(1), Money(100)}};
    economy::circulation::MerchantRestockCycle restock{1, "run", std::string(64, 'a'), {{1, 1}, {0, 0}, {0, 0}}, 20,
        {{farm, wheat, Money(5), 1}}, {{merchant, {{product}, Money(0), Money(0)}}}};
    auto wrong_history = restock;
    wrong_history.merchants.at(merchant).products.front().history.push_back({1, {}});
    EXPECT_FALSE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                             CirculationDayStages{&employment, nullptr, nullptr, nullptr, &wrong_history}));
    EXPECT_EQ(runtime->currentDay(), 0u);
    EXPECT_TRUE(runtime->incomeHistory().empty());
    runtime->beginDay(1);
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr,
                           CirculationDayStages{&employment, nullptr, nullptr, nullptr, &restock}));
    runtime->commitDay(1);
    EXPECT_EQ(restock.results.at(merchant).secured.at(wheat), Quantity(4));
    EXPECT_EQ(restock.results.at(merchant).capacity_reserved_for_sales, Quantity(4));
    EXPECT_EQ(restock.results.at(merchant).spending, Money(20));
    EXPECT_EQ(runtime->merchantHandling(merchant, 1)->handled, Quantity(8));
    EXPECT_EQ(runtime->merchantHandling(merchant, 1)->labor_used, Quantity(2));
    EXPECT_EQ(runtime->balance(merchant, "小麦"), 0);
    const auto trades = runtime->trades();
    ASSERT_EQ(trades.size(), 5u);
    EXPECT_EQ(trades.front().time.phase, 7u);
    for (auto row = trades.begin() + 1; row != trades.end(); ++row) EXPECT_EQ(row->time.phase, 8u);
    EXPECT_TRUE(runtime->audit());
}

struct BudgetRoutingCell {
    const char* name;
    bool publish_wheat;
    std::int64_t wheat_retail;
    bool observe;
    std::optional<std::int64_t> confirmed_wheat_target{};
    std::int64_t spendable = 7;
    std::optional<std::int64_t> confirmed_budget{};
};

void exerciseBudgetRouting(std::initializer_list<BudgetRoutingCell> cells) {
    using namespace economy::circulation;
    constexpr std::int64_t shop_owner_labor = 2;
    constexpr std::int64_t shop_opening_handling = 8;
    std::string common_opening, baseline_journal;
    for (const auto& cell : cells) {
        SCOPED_TRACE(cell.name);
        auto configured = fourPersonFixture();
        const auto configured_actor = [&](const char* key) { return configured.registry.actorByKey(key).id; };
        const auto configured_shop = configured_actor("merchant");
        const auto& products = configured.settings.values().products;
        configured.quotes.at("bread-wholesale").price = Money(7);
        configured.quotes.emplace("wheat-retail", FixtureQuote{configured_shop, products.wheat,
            TradeChannel::Retail, Money(cell.wheat_retail), configured.registry.storeFor(configured_shop)});
        if (cell.publish_wheat) {
            configured.quotes.emplace("wheat-wholesale", FixtureQuote{configured_actor("farm"), products.wheat,
                TradeChannel::Wholesale, Money(7), {}});
        }
        const auto shop_cash = 10 + cell.spendable;
        configured.opening_cash.at(configured.registry.accountFor(configured_shop).id) = Money(shop_cash);
        configured.opening_cash.at(configured.registry.accountFor(configured_actor("government")).id) = Money(100 - shop_cash);
        ConfiguredVillage village(std::move(configured));
        const auto& fixture = village.fixture();
        const auto& registry = fixture.registry;
        const auto actor = [&](const char* key) { return registry.actorByKey(key).id; };
        const auto farm = actor("farm"), bakery = actor("bakery"), shop = actor("merchant");
        const auto wheat = fixture.settings.values().products.wheat;
        const auto bread = fixture.settings.values().products.bread;
        auto stock = village.goodsSetup();
        stock.balances.emplace(std::make_pair(farm, wheat), Quantity(3));
        stock.balances.emplace(std::make_pair(bakery, bread), Quantity(3));
        stock.balances.emplace(std::make_pair(shop, bread), Quantity(1));
        stock.book_values.emplace(std::make_pair(shop, bread), Money(7));
        for (const auto& [person, life] : fixture.settings.values().life) {
            stock.balances.emplace(std::make_pair(person, bread), Quantity(1));
        }
        auto goods = std::make_shared<RuntimeGoods>(registry, stock, fixture.product_labels,
                                                    fixture.opening_cash, fixture.fiscal);
        std::vector<Person> people;
        std::vector<Business> businesses;
        Government government;
        LoanProvider lender;
        Market market;
        village.initialize(people, businesses, government, lender, market);
        village.install(*goods);
        for (auto& person : people) person.runtime_goods = goods;
        for (auto& business : businesses) business.runtime_goods = goods;
        government.runtime_goods = lender.runtime_goods = goods;
        market.bindGoods(goods);
        std::vector<TradeRoute> routes;

        const auto path = std::filesystem::temp_directory_path() / ("restock-budget-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
        } cleanup{path};
        const auto read = [&] {
            std::ifstream in(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        goods->startJournal(std::make_shared<SettlementJournal>(path), "local-two-product-budget");
        goods->beginDay(1);
        const auto opening = read();
        ASSERT_FALSE(opening.empty());
        if (common_opening.empty()) common_opening = opening;
        EXPECT_EQ(opening, common_opening);
        const auto& ledger = goods->ledger();
        EXPECT_EQ(goods->totalCash(), fixture.cash_total.value());
        ASSERT_EQ(goods->cash(shop), shop_cash);
        ASSERT_EQ(ledger.saleableQuantity(farm, wheat), Quantity(3));
        ASSERT_EQ(ledger.saleableQuantity(bakery, bread), Quantity(3));
        ASSERT_EQ(ledger.saleableQuantity(shop, wheat), Quantity(0));
        ASSERT_EQ(ledger.saleableQuantity(shop, bread), Quantity(1));

        auto day = village.prepare(1, *goods);
        day.primary.plans.clear();
        day.procurement.plans.clear();
        day.processing.plans.clear();
        auto& employment = day.employment.plan;
        employment.businesses = {{shop, EmploymentTarget{
            Quantity(shop_owner_labor), Quantity(shop_owner_labor), Quantity(shop_owner_labor), Money(2), Money(0)}}};
        employment.looking_for_work.clear();
        employment.allowed_employers.clear();
        day.restock.preferences = {{1, 1}, {1000, 1000}, {0, 0}};
        const auto facts = [](ProductId product, std::int64_t demand, std::int64_t retail) {
            return MerchantProductFacts{product, Quantity(demand), {}, Quantity(0), Money(0), {}, Money(7),
                                        {Money(retail), Money(1), Money(100)}};
        };
        // List bread first so the planner must order by shortage share rather than the fixture's input order.
        day.restock.merchants.at(shop) = {{facts(bread, 2, 8), facts(wheat, 1, cell.wheat_retail)},
                                         Money(10), Money(0)};
        if (cell.confirmed_budget) {
            day.restock.merchants.at(shop).confirmed_stock_budget = Money(*cell.confirmed_budget);
        }
        if (cell.confirmed_wheat_target) {
            auto& plan = day.restock.merchants.at(shop);
            plan.confirmed_target = {{wheat, Quantity(*cell.confirmed_wheat_target)}, {bread, Quantity(2)}};
            if (cell.observe) {
                // Isolate the forecast target from the confirmed target using the public planning function.
                const auto forecast = planMerchantRestocking(shop, 1, plan.products, {}, Money(0),
                    plan.tomorrow_reserve, plan.repayment_reserve, day.restock.preferences,
                    *registry.actor(*registry.actor(shop).owner_person_id).personality);
                ASSERT_EQ(forecast.size(), 2U);
                for (const auto& item : forecast) {
                    EXPECT_EQ(item.target, Quantity(item.product == wheat ? 1 : 2));
                    std::cout << "BUDGET_FORECAST_TARGET," << cell.name << ','
                              << (item.product == wheat ? "wheat" : "bread") << ',' << item.target.value() << '\n';
                }
            }
        }
        day.restock.observe_limits = cell.observe;
        auto pipeline = day.stages();
        pipeline.funding = [] {};
        pipeline.distribution = [] {};
        ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
        village.close(day, *goods, market);
        goods->commitDay(1);
        ASSERT_EQ(ledger.lastCommittedDay(), 1U);
        ASSERT_TRUE(goods->audit());
        EXPECT_EQ(goods->totalCash(), fixture.cash_total.value());
        EXPECT_TRUE(goods->incomeHistory().empty());
        EXPECT_TRUE(goods->loanHistory().empty());
        EXPECT_TRUE(goods->spendingHistory().empty());

        const auto& restocked = day.restock.results.at(shop);
        const auto budget_ceiling = std::min(cell.spendable, cell.confirmed_budget.value_or(cell.spendable));
        EXPECT_LE(restocked.spending.value(), budget_ceiling);
        EXPECT_EQ(goods->cash(shop), shop_cash - restocked.spending.value());
        std::array<std::int64_t, 2> acquired{}, spent{};
        for (const auto& trade : goods->trades()) {
            EXPECT_EQ(trade.time.phase, 7U);
            EXPECT_EQ(trade.buyer, shop);
            ASSERT_TRUE(trade.product == wheat || trade.product == bread);
            const auto i = trade.product == wheat ? 0U : 1U;
            EXPECT_EQ(trade.seller, i == 0U ? farm : bakery);
            EXPECT_EQ(trade.unit_price, Money(7));
            acquired[i] += trade.quantity.value();
            spent[i] += trade.amount.value();
        }
        EXPECT_EQ(restocked.spending.value(), spent[0] + spent[1]);
        const auto handling = ledger.merchantHandling(shop, 1);
        ASSERT_TRUE(handling);
        EXPECT_EQ(handling->handled.value(), acquired[0] + acquired[1]);
        EXPECT_EQ(handling->labor_used.value(), (handling->handled.value() + 3) / 4);
        const auto owner = *registry.actor(shop).owner_person_id;
        std::int64_t allocated = 0;
        for (const auto& entry : ledger.laborHistory()) {
            if (entry.employer != shop || entry.kind != LaborEntryKind::Allocated) continue;
            EXPECT_EQ(entry.worker, owner);
            EXPECT_EQ(entry.time.day, 1U);
            EXPECT_EQ(entry.time.phase, 3U);
            EXPECT_EQ(entry.wage, Money(0));
            allocated += entry.units.value();
        }
        EXPECT_EQ(allocated, shop_owner_labor);
        const auto wheat_target = cell.confirmed_wheat_target.value_or(1);
        const auto wheat_units = cell.publish_wheat && cell.wheat_retail == 8
            ? std::min(wheat_target, budget_ceiling / 7) : 0;
        const auto bread_units = std::min<std::int64_t>(1, budget_ceiling / 7 - wheat_units);
        for (const auto i : {0U, 1U}) {
            const auto product = i == 0U ? wheat : bread;
            const auto supplier = i == 0U ? farm : bakery;
            const auto wholesale = ledger.findQuote(supplier, product, 1, TradeChannel::Wholesale);
            ASSERT_EQ(wholesale.has_value(), i == 1U || cell.publish_wheat);
            if (wholesale) {
                EXPECT_EQ(wholesale->unit_price, Money(7));
            }
            const auto retail = ledger.findQuote(shop, product, 1, TradeChannel::Retail);
            ASSERT_TRUE(retail);
            EXPECT_EQ(retail->unit_price, Money(i == 0U ? cell.wheat_retail : 8));
            EXPECT_EQ(ledger.saleableQuantity(supplier, product).value(), 3 - acquired[i]);
            EXPECT_EQ(ledger.saleableQuantity(shop, product).value(), static_cast<std::int64_t>(i) + acquired[i]);
            EXPECT_EQ(goods->cash(supplier), 100 + spent[i]);
            const auto secured = restocked.secured.find(product);
            EXPECT_EQ(secured == restocked.secured.end() ? 0 : secured->second.value(), acquired[i]);
            const auto intent = ledger.productIntent(shop, 1, product);
            const auto units = i == 0U ? wheat_units : bread_units;
            EXPECT_EQ(intent.has_value(), units != 0);
            EXPECT_EQ(acquired[i], units);
            EXPECT_EQ(spent[i], units * 7);
            if (intent) {
                EXPECT_EQ(intent->initial_budget, Money(units * 7));
                EXPECT_EQ(intent->purchased_units.value(), acquired[i]);
                EXPECT_EQ(intent->spent.value(), spent[i]);
            } else {
                EXPECT_EQ(acquired[i], 0);
            }
            if (cell.observe) {
                const auto& limits = restocked.observed_limits.at(product);
                const auto target = i == 0U ? wheat_target : 2;
                EXPECT_EQ(limits.margin_bps, 1000);
                EXPECT_EQ(limits.target, Quantity(target));
                EXPECT_EQ(limits.desired, Quantity(i == 0U ? wheat_target : 1));
                // A zero shortage moves wheat behind bread in the existing shortage-rate order.
                const auto earlier_fills = wheat_target == 0
                    ? (i == 0U ? acquired[1] : 0) : (i == 0U ? 0 : acquired[0]);
                EXPECT_EQ(limits.handling.value(), shop_opening_handling - earlier_fills);
                EXPECT_EQ(limits.usable_budget, Money(units * 7));
                std::cout << "BUDGET_ROUTE," << cell.name << ',' << (i == 0U ? "wheat" : "bread")
                          << ',' << wholesale.has_value() << ',' << retail->unit_price.value() << ','
                          << limits.handling.value() << ',' << limits.target.value() << ',' << limits.desired.value()
                          << ',' << limits.usable_budget.value() << ',' << intent.has_value() << ',' << acquired[i]
                          << ',' << spent[i] << ',' << goods->cash(shop) << ','
                          << ledger.saleableQuantity(shop, product).value() << '\n';
            }
        }
        for (const auto& trace : ledger.committedDecisionDay(1)) {
            if (trace.actor == shop && trace.time.phase == 7 && trace.kind == DecisionTraceKind::Choice) {
                std::cout << "BUDGET_ROUTE_CHOICE," << cell.name << ',' << trace.candidate_id << ',' << trace.reason << '\n';
            }
        }
        const auto journal = read();
        ASSERT_FALSE(journal.empty());
        if (!cell.observe) {
            EXPECT_TRUE(restocked.observed_limits.empty());
            EXPECT_EQ(journal, baseline_journal);
        } else if (baseline_journal.empty()) {
            baseline_journal = journal;
        }
    }
}

TEST(MerchantHandlingTest, ObservesBudgetRoutingBetweenTwoProductsInACommittedDay) {
    exerciseBudgetRouting({{"below-target", true, 7, true}, {"no-wheat-offer", false, 7, true},
                           {"attractive-wheat", true, 8, true}, {"below-target-off", true, 7, false}});
}

TEST(MerchantHandlingTest, ObservesBudgetRoutingWithAConfirmedZeroRestockTarget) {
    exerciseBudgetRouting({{"confirmed-zero", true, 8, true, 0}, {"confirmed-zero-no-wheat", false, 8, true, 0},
                           {"confirmed-one", true, 8, true, 1}, {"confirmed-zero-off", true, 8, false, 0}});
}

TEST(MerchantHandlingTest, FundsIncreasedRestockTargetWithoutExceedingConfirmedBudget) {
    exerciseBudgetRouting({{"confirmed-two", true, 8, true, 2, 14},
                           {"forecast-fallback", true, 8, true, {}, 14},
                           {"confirmed-two-capped", true, 8, true, 2, 14, 7}});
}

} // namespace
