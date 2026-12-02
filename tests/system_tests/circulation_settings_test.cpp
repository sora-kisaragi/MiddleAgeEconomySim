#include "circulation/fixture.h"

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

using namespace economy;
using namespace economy::circulation;

TEST(CirculationSettingsTest, FirstCapacityComesFromExplicitDayZero) {
    const auto fixture = fourPersonFixture();
    const auto person = fixture.registry.actorByKey("p0").id;
    EXPECT_EQ(fixture.settings.totalNeed(), Quantity(8));
    for (std::int64_t fulfilled = 0; fulfilled <= 2; ++fulfilled) {
        const auto settings = lifeBoundaryFixture(fixture, Quantity(fulfilled));
        auto opening = fixture.goodsSetup();
        opening.balances.emplace(std::make_pair(person, settings.values().products.wheat), Quantity(100));
        opening.worker_capacity.emplace(person, settings.firstCapacity(person));
        const SettlementService service(fixture.registry, fixture.opening_cash, {}, opening, fixture.fiscal);
        EXPECT_EQ(service.goodsBalance(person, settings.values().products.wheat), Quantity(100));
        EXPECT_EQ(service.remainingCapacity(person), Quantity(4 + 2 * fulfilled));
    }
}

TEST(CirculationSettingsTest, RejectsMissingAndInvalidValuesBeforeLedgerConstruction) {
    const auto fixture = fourPersonFixture();
    const auto person = fixture.registry.actorByKey("p0").id;
    const auto merchant = fixture.registry.actorByKey("merchant").id;
    const auto bakery = fixture.registry.actorByKey("bakery").id;
    const auto check = [&](const auto& edit) {
        auto input = fixture.settings.values();
        edit(input);
        EXPECT_THROW(validateSettings(fixture.registry, input), std::invalid_argument);
    };
    check([](auto& s) { s.schema = 0; });
    check([](auto& s) { s.coefficient_version = "unregistered"; });
    check([&](auto& s) { s.life.at(person).need = 0; });
    check([&](auto& s) { s.life.at(person).labor_min = 9; });
    check([&](auto& s) { s.day_zero.at(person).fulfilled = -1; });
    check([&](auto& s) { s.day_zero.erase(person); });
    check([&](auto& s) { s.day_zero.at(person).fasting_days = 1; });
    check([&](auto& s) { s.life.emplace(ActorId(999), s.life.at(person)); });
    check([](auto& s) { s.food_units.at(s.products.wheat) = 0; });
    check([](auto& s) { s.products.bread = s.products.wood; });
    check([](auto& s) { s.recipes.at("bread").labor_with_tool = 0; });
    check([](auto& s) { s.recipes.at("bread").inputs.emplace(ProductId(999), 1); });
    check([&](auto& s) { s.producers.at(bakery).procurement.clear(); });
    check([&](auto& s) { s.producers.at(bakery).recipe = "missing"; });
    check([&](auto& s) { s.merchants.at(merchant).units_per_labor = 0; });
    check([&](auto& s) { s.merchants.at(merchant).max_slots = -1; });
    check([](auto& s) { s.tools.acquisition_delay = 0; });
    check([](auto& s) { s.tools.wear_per_batch = s.tools.durability + 1; });
}

TEST(CirculationSettingsTest, RejectsIntermediateProductsAndAggregatesAboveSignedRange) {
    const auto fixture = fourPersonFixture();
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    const auto person = fixture.registry.actorByKey("p0").id;
    const auto bakery = fixture.registry.actorByKey("bakery").id;
    const auto merchant = fixture.registry.actorByKey("merchant").id;
    const auto check = [&](const auto& edit) {
        auto input = fixture.settings.values();
        edit(input);
        EXPECT_THROW(validateSettings(fixture.registry, input), std::overflow_error);
    };
    check([&](auto& s) { s.life.at(person).labor_base = max; });
    check([&](auto& s) { s.food_units.at(s.products.bread) = max; });
    check([&](auto& s) { s.recipes.at("bread").inputs.at(s.products.wheat) = max; });
    check([&](auto& s) { s.recipes.at("tool").units_per_batch = max; });
    check([&](auto& s) { s.producers.at(bakery).max_daily_batches = max; });
    check([&](auto& s) { s.producers.at(bakery).max_slots = max; });
    check([&](auto& s) { s.producers.at(bakery).target_stock_days = max; });
    check([&](auto& s) { s.merchants.at(merchant).units_per_labor = max; });
    check([&](auto& s) { s.tools.acquisition_delay = max; });
    check([&](auto& s) {
        // Each producer's coefficient is individually representable.
        s.recipes.at("bread").labor_without_tool = max / 2;
        s.recipes.at("grain").labor_without_tool = 2;
    });
    EXPECT_EQ(checkedScaleDown(max, max - 1, max), max - 1);
    EXPECT_EQ(checkedScaleDown(max, 1, 2), max / 2);
}

TEST(CirculationSettingsTest, SnapshotKeepsInputsAndManifestIsReproducible) {
    const auto first = fourPersonFixture();
    auto working = first.settings.values();
    const auto frozen = validateSettings(first.registry, working);
    working.recipes.at("bread").units_per_batch = 999;
    EXPECT_EQ(frozen.values().recipes.at("bread").units_per_batch, 2);

    const auto rendered = fixtureManifest(first);
    EXPECT_EQ(rendered, fixtureManifest(fourPersonFixture(0, true)));
    EXPECT_NE(rendered, fixtureManifest(fourPersonFixture(73)));
    const auto path = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "fixtures/circulation/v1/four-person.manifest";
    std::ifstream file(path, std::ios::binary);
    ASSERT_TRUE(file.good()) << path;
    const std::string persisted((std::istreambuf_iterator<char>(file)), {});
    EXPECT_EQ(rendered, persisted);
}

TEST(CirculationSettingsTest, FourPersonDecisionsReproduceCashAndProfitThroughSettlement) {
    const auto fixture = fourPersonFixture();
    const auto& s = fixture.settings.values();
    auto opening = fixture.goodsSetup();
    ASSERT_TRUE(opening.balances.empty());
    ASSERT_TRUE(opening.tools.empty());
    SettlementService service(fixture.registry, fixture.opening_cash, {}, opening, fixture.fiscal);
    ASSERT_EQ(service.totalCash(), fixture.cash_total);
    const auto government = fixture.registry.institution(ActorKind::Government);
    constexpr std::uint64_t day = 1;
    std::uint64_t sequence = 0;
    const std::string hash(64, 'a');
    auto advance = service.execute(LaborDayCommand{CommandId(++sequence), hash, service.stateVersion(),
                                     GameTime(day, 1, sequence), government, {}, LaborDayAction::Advance, {}});
    ASSERT_EQ(advance.status, SettlementStatus::Succeeded);
    std::map<ActorId, Quantity> capacities;
    for (const auto& [person, life] : s.life) {
        (void)life;
        capacities.emplace(person, fixture.settings.firstCapacity(person));
    }
    auto capacity = service.execute(LaborDayCommand{CommandId(++sequence), hash, service.stateVersion(),
                                      GameTime(day, 1, sequence), government, {}, LaborDayAction::SetCapacity, capacities});
    ASSERT_EQ(capacity.status, SettlementStatus::Succeeded);
    std::map<std::string, Quote> quotes;
    for (const auto& [key, q] : fixture.quotes) {
        quotes.emplace(key, service.publishQuote(q.seller, q.product, q.price, day, 1, q.channel, q.store));
    }
    std::int64_t merchant_handling = 0;
    std::int64_t merchant_labor = 0;
    for (const auto& step : fixture.steps) {
        SCOPED_TRACE(::testing::Message() << step.phase << " actor " << step.actor.value());
        const auto id = CommandId(++sequence);
        const auto version = service.stateVersion();
        const GameTime time(day, step.phase, sequence);
        const auto& actor = fixture.registry.actor(step.actor);
        const auto controller = actor.kind == ActorKind::Person
            ? std::optional<ActorId>(actor.id) : actor.owner_person_id;
        const Quantity count(step.quantity);
        switch (step.activity) {
            case Activity::Hire: {
                std::int64_t wage;
                std::int64_t slot_limit;
                if (s.producers.count(actor.id)) {
                    const auto& profile = s.producers.at(actor.id);
                    wage = profile.wage_per_slot;
                    slot_limit = profile.max_slots;
                } else {
                    const auto& profile = s.merchants.at(actor.id);
                    wage = profile.wage_per_slot;
                    slot_limit = profile.max_slots;
                    merchant_labor = checkedAdd(merchant_labor, step.quantity);
                }
                ASSERT_TRUE(step.worker);
                EXPECT_LE(step.quantity, slot_limit);
                EXPECT_LE(count.value(), fixture.settings.firstCapacity(*step.worker).value());
                const auto result = service.execute(EmploymentCommand{
                    id, hash, version, time, actor.id, controller, *step.worker,
                    count, Money(checkedMultiply(wage, count.value()))});
                ASSERT_EQ(result.status, SettlementStatus::Succeeded);
                break;
            }
            case Activity::Produce: {
                const auto& profile = s.producers.at(actor.id);
                EXPECT_EQ(step.reference, profile.recipe);
                EXPECT_LE(step.quantity, profile.max_daily_batches);
                const auto& recipe = s.recipes.at(step.reference);
                const auto result = service.execute(GoodsFlowCommand{
                    id, hash, version, time, actor.id, controller, GoodsFlowKind::Production, recipe.output,
                    count.multiply(recipe.units_per_batch), {}, count.multiply(recipe.labor_without_tool)});
                ASSERT_EQ(result.status, SettlementStatus::Succeeded);
                break;
            }
            case Activity::Buy: {
                const auto& quote = quotes.at(step.reference);
                const auto result = service.execute(TradeCommand{
                    id, hash, version, time, actor.id, controller, quote.id, quote.price_version,
                    count, quote.unit_price.multiply(count.value()), false});
                ASSERT_EQ(result.status, SettlementStatus::Succeeded);
                if (s.merchants.count(actor.id) || s.merchants.count(quote.seller)) merchant_handling += count.value();
                break;
            }
            case Activity::Process: {
                const auto& profile = s.producers.at(actor.id);
                EXPECT_EQ(step.reference, profile.recipe);
                EXPECT_LE(step.quantity, profile.max_daily_batches);
                const auto result = service.execute(GoodsProcessingCommand{
                    id, hash, version, time, actor.id, controller, step.reference, count});
                ASSERT_EQ(result.status, SettlementStatus::Succeeded);
                break;
            }
            case Activity::Eat: {
                ASSERT_TRUE(step.product);
                const auto result = service.execute(GoodsFlowCommand{
                    id, hash, version, time, actor.id, controller, GoodsFlowKind::Consumption, *step.product, count, {}});
                ASSERT_EQ(result.status, SettlementStatus::Succeeded);
                EXPECT_EQ(count.multiply(s.food_units.at(*step.product)), Quantity(s.life.at(actor.id).need));
                break;
            }
        }
    }
    ASSERT_EQ(s.merchants.size(), 1U);
    EXPECT_EQ(merchant_handling, checkedMultiply(merchant_labor, s.merchants.begin()->second.units_per_labor));
    EXPECT_EQ(merchant_handling, 8);
    EXPECT_EQ(service.totalCash(), fixture.cash_total);
    for (const auto& [actor, expected] : fixture.closing_cash) {
        EXPECT_EQ(service.balance(fixture.registry.accountFor(actor).id), expected);
        for (auto product : s.products.ids()) EXPECT_EQ(service.goodsBalance(actor, product), Quantity(0));
    }
    for (const auto& [actor, expected] : fixture.profit) {
        EXPECT_EQ(service.accounting(actor).profit, expected);
    }
    ASSERT_EQ(service.incomeHistory().size(), 4U);
    for (const auto& row : service.incomeHistory()) {
        EXPECT_EQ(row.gross, Money(12));
        EXPECT_EQ(row.tax, Money(1));
    }
}

TEST(CirculationSettingsTest, BreadBoundaryIsReproducibleThroughProcessing) {
    const auto fixture = fourPersonFixture();
    const auto& config = fixture.settings.values();
    const auto baker = fixture.registry.actorByKey("bakery").id;
    const auto owner = fixture.registry.actor(baker).owner_person_id;
    const BreadBoundary boundary;
    auto setup = fixture.goodsSetup();
    setup.balances.emplace(std::make_pair(baker, config.products.wheat), Quantity(boundary.wheat));
    setup.balances.emplace(std::make_pair(baker, config.products.wood), Quantity(boundary.wood));
    ASSERT_TRUE(owner);
    setup.worker_capacity.emplace(*owner, Quantity(boundary.labor));
    setup.labor.emplace(baker, Quantity(boundary.labor));
    SettlementService service(fixture.registry, fixture.opening_cash, {}, setup, fixture.fiscal);
    const auto command = [&](std::uint64_t id, std::int64_t batches) {
        return GoodsProcessingCommand{CommandId(id), std::string(64, 'a'), service.stateVersion(),
                                      GameTime(1, 6, id), baker, owner, "bread", Quantity(batches)};
    };
    EXPECT_EQ(service.execute(command(1, boundary.planned_batches)).status, SettlementStatus::Rejected);
    EXPECT_EQ(service.availableLabor(baker), Quantity(boundary.labor));
    ASSERT_EQ(service.execute(command(2, boundary.feasible_batches)).status, SettlementStatus::Succeeded);
    EXPECT_EQ(service.goodsBalance(baker, config.products.wheat), Quantity(boundary.wheat_remaining));
    EXPECT_EQ(service.goodsBalance(baker, config.products.wood), Quantity(boundary.wood_remaining));
    EXPECT_EQ(service.goodsBalance(baker, config.products.bread), Quantity(boundary.bread));
    EXPECT_EQ(service.availableLabor(baker), Quantity(boundary.labor_remaining));
}
