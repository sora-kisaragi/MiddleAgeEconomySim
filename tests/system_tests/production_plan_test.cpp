#include "circulation/fixture.h"
#include "circulation/production_plan.h"

#include <gtest/gtest.h>

using namespace economy;
using namespace economy::circulation;

namespace {

PlanningFacts bakeryFacts(const FourPersonFixture& fixture, Money cash) {
    return PlanningFacts{fixture.registry.actorByKey("bakery").id, 1, 1, cash,
                         Quantity(0), Quantity(4), {}, {}, {}, {}};
}

void addFixtureOffers(const FourPersonFixture& fixture, SettlementService& settlement,
                      PlanningFacts& input) {
    for (const auto& entry : fixture.quotes) {
        const auto& q = entry.second;
        if (q.channel != TradeChannel::ProducerInput) continue;
        const auto quote = settlement.publishQuote(q.seller, q.product, q.price, 1, 1, q.channel, q.store);
        input.offers.push_back({quote, settlement.goodsBalance(q.seller, q.product)});
    }
}

} // namespace

TEST(ProductionPlanTest, BudgetConstrainedPlanCanPayRealWagesAndAllRequiredInputs) {
    const auto f = fourPersonFixture();
    auto input = bakeryFacts(f, Money(11));
    const auto& products = f.settings.values().products;
    const auto& registry = f.registry;
    const auto bakery = input.business;
    const auto worker = registry.actorByKey("p2").id;
    auto setup = f.goodsSetup();
    setup.balances.emplace(std::make_pair(registry.actorByKey("farm").id, products.wheat), Quantity(4));
    setup.balances.emplace(std::make_pair(registry.actorByKey("forest").id, products.wood), Quantity(2));
    setup.worker_capacity.emplace(worker, Quantity(8));
    SettlementService settlement(registry, {{registry.accountFor(bakery).id, input.available_cash}}, {}, setup, f.fiscal);
    addFixtureOffers(f, settlement, input);
    input.tool_budget_ceiling = Money(20);
    input.stock_purchase_ceiling = Money(20);
    input.reserve_ceiling = Money(20);

    const auto plan = planProduction(f.settings, input);
    EXPECT_EQ(plan.target_batches, Quantity(2));
    ASSERT_EQ(plan.planned_batches, Quantity(1));
    EXPECT_EQ(plan.jobs, Quantity(2));
    EXPECT_EQ(plan.required_material.at(products.wheat), Quantity(2));
    EXPECT_EQ(plan.required_material.at(products.wood), Quantity(1));
    EXPECT_EQ(plan.budget.wages, Money(6));
    EXPECT_EQ(plan.budget.materials, Money(5));
    EXPECT_EQ(plan.budget.total(), input.available_cash);
    EXPECT_EQ(plan.forecast_unit_cost, Money(6));

    std::uint64_t seq = 1;
    const std::string hash(64, 'a');
    const auto hire = settlement.execute(EmploymentCommand{CommandId(seq), hash, settlement.stateVersion(),
        GameTime(1, 3, seq), bakery, worker, worker, plan.jobs, plan.budget.wages});
    ASSERT_EQ(hire.status, SettlementStatus::Succeeded);
    ASSERT_EQ(plan.material_orders.size(), 2U);
    for (const auto& order : plan.material_orders) {
        const auto offer = std::find_if(input.offers.begin(), input.offers.end(),
                                        [&](const auto& term) { return term.quote.id == order.quote; });
        ASSERT_NE(offer, input.offers.end());
        ++seq;
        const auto trade = settlement.execute(TradeCommand{CommandId(seq), hash, settlement.stateVersion(),
            GameTime(1, 5, seq), bakery, worker, order.quote, offer->quote.price_version,
            order.quantity, order.payment, false});
        ASSERT_EQ(trade.status, SettlementStatus::Succeeded);
    }
    ++seq;
    const auto production = settlement.execute(GoodsProcessingCommand{CommandId(seq), hash, settlement.stateVersion(),
        GameTime(1, 6, seq), bakery, worker, plan.recipe, plan.planned_batches});
    ASSERT_EQ(production.status, SettlementStatus::Succeeded);
    EXPECT_EQ(settlement.goodsBalance(bakery, products.bread), Quantity(2));
    EXPECT_EQ(settlement.inventoryBookValue(bakery, products.bread), Money(5));
    EXPECT_EQ(settlement.balance(registry.accountFor(bakery).id), Money(0));
    EXPECT_EQ(settlement.totalCash(), Money(11));

    input.available_cash = Money(10);
    const auto revised = planProduction(f.settings, input);
    EXPECT_EQ(revised.planned_batches, Quantity(0));
    EXPECT_TRUE(revised.material_orders.empty());
}

TEST(ProductionPlanTest, UsesLatestIntentRevisionAndSevenCommittedDaysIncludingZeros) {
    std::vector<DemandDay> history{
        {1, {{IntentId(1), 1, Quantity(100), Quantity(0)}}},
        {2, {}},
        {3, {{IntentId(2), 1, Quantity(0), Quantity(4)},
             {IntentId(2), 2, Quantity(2), Quantity(1)},
             {IntentId(2), 2, Quantity(2), Quantity(1)}}},
        {4, {}}, {5, {}}, {6, {}}, {7, {}},
        {8, {{IntentId(3), 1, Quantity(4), Quantity(2)}}}};
    const auto result = forecastDemand(9, history, Quantity(99));
    EXPECT_EQ(result.units, Quantity(9));
    EXPECT_EQ(result.days, 7);
    const auto f = fourPersonFixture();
    auto input = bakeryFacts(f, Money(100));
    input.day = 9;
    input.history = history;
    EXPECT_EQ(planProduction(f.settings, input).stock_target, Quantity(2));
    EXPECT_EQ(forecastDemand(1, {}, Quantity(99)).units, Quantity(99));
    EXPECT_EQ(forecastDemand(2, {{1, {}}}, Quantity(99)).units, Quantity(0));
    EXPECT_THROW(forecastDemand(3, {{1, {}}}, Quantity(99)), std::invalid_argument);
    const auto invalid_counter = std::uint64_t{1} << 63;
    EXPECT_THROW(forecastDemand(invalid_counter, {}, Quantity(99)), std::invalid_argument);
    input.plan_version = invalid_counter;
    EXPECT_THROW(planProduction(f.settings, input), std::invalid_argument);

    history[2].outcomes.push_back({IntentId(2), 1, Quantity(4), Quantity(0)});
    EXPECT_THROW(forecastDemand(9, history, Quantity(99)), std::invalid_argument);
    std::reverse(history[2].outcomes.begin(), history[2].outcomes.end());
    EXPECT_THROW(forecastDemand(9, history, Quantity(99)), std::invalid_argument);
}

TEST(ProductionPlanTest, OwnedMaterialsRequireNoRepurchaseAndDiscretionaryCapsShareCash) {
    const auto f = fourPersonFixture();
    auto input = bakeryFacts(f, Money(9));
    const auto& p = f.settings.values().products;
    input.owned_material = {{p.wheat, Quantity(2)}, {p.wood, Quantity(1)}};
    input.owned_unit_estimate = {{p.wheat, Money(2)}, {p.wood, Money(1)}};
    input.available_tool_batches = Quantity(1);
    input.estimated_wear_per_batch = Money(2);
    input.tool_budget_ceiling = Money(2);
    input.stock_purchase_ceiling = Money(3);
    input.reserve_ceiling = Money(100);
    const auto plan = planProduction(f.settings, input);
    ASSERT_EQ(plan.planned_batches, Quantity(1));
    EXPECT_EQ(plan.jobs, Quantity(1));
    EXPECT_TRUE(plan.material_orders.empty());
    EXPECT_EQ(plan.budget.materials, Money(0));
    EXPECT_EQ(plan.forecast_unit_cost, Money(5)); // (3 wages + 5 material + 2 wear) / 2
    EXPECT_EQ(plan.budget.tools, Money(2));
    EXPECT_EQ(plan.budget.purchase_stock, Money(3));
    EXPECT_EQ(plan.budget.reserve, Money(1));
    EXPECT_EQ(plan.budget.total(), input.available_cash);
    EXPECT_EQ(operatingReserve(plan, Money(7)), Money(7));
    auto missing_estimate = input;
    missing_estimate.owned_unit_estimate.clear();
    EXPECT_THROW(planProduction(f.settings, missing_estimate), std::invalid_argument);

    input.saleable_stock = Quantity(10);
    input.initial_unit_estimate = Money(71);
    EXPECT_EQ(planProduction(f.settings, input).forecast_unit_cost, Money(71));
    input.last_unit_estimate = Money(72);
    const auto no_production = planProduction(f.settings, input);
    EXPECT_EQ(no_production.planned_batches, Quantity(0));
    EXPECT_EQ(no_production.forecast_unit_cost, Money(72));
}

TEST(ProductionPlanTest, QuoteCandidatesObeyPermittedSourcesAndPricePolicy) {
    const auto f = fourPersonFixture();
    auto input = bakeryFacts(f, Money(100));
    const auto seller = f.registry.actorByKey("merchant").id;
    const auto& p = f.settings.values().products;
    const auto store = f.registry.storeFor(seller);
    input.offers = {
        {{QuoteId(1), seller, p.wheat, Money(1), 1, 1, TradeChannel::ProducerInput, store}, Quantity(4)},
        {{QuoteId(2), seller, p.wood, Money(1), 1, 1, TradeChannel::ProducerInput, store}, Quantity(2)}};
    EXPECT_EQ(planProduction(f.settings, input).planned_batches, Quantity(0));
    auto config = f.settings.values();
    config.producers.at(input.business).procurement.at(p.wheat).insert(ProcurementRoute::Merchant);
    config.producers.at(input.business).procurement.at(p.wood).insert(ProcurementRoute::Merchant);
    const auto allowed = validateSettings(f.registry, config);
    EXPECT_EQ(planProduction(allowed, input).planned_batches, Quantity(2));
    auto invalid = input;
    invalid.offers.push_back(invalid.offers.front());
    EXPECT_THROW(planProduction(allowed, invalid), std::invalid_argument);

    input.initial_forecast = Quantity(10);
    input.available_cash = Money(0);
    input.initial_unit_estimate = Money(100);
    input.price = PriceLimits{Money(120), Money(1), Money(500), {}, 2000, 1000, 1000, 3000};
    for (const auto& [stock, price] : std::vector<std::pair<std::int64_t, std::int64_t>>{{5, 125}, {10, 120}, {15, 115}}) {
        input.saleable_stock = Quantity(stock);
        EXPECT_EQ(planProduction(allowed, input).tomorrow_quote, Money(price));
    }
    input.price->fixed = Money(98);
    EXPECT_EQ(planProduction(allowed, input).tomorrow_quote, Money(98));
    input.price->fixed.reset();
    input.price->minimum = Money(117);
    EXPECT_EQ(planProduction(allowed, input).tomorrow_quote, Money(117));
}

TEST(ProductionPlanTest, RegisteredRetailStoreCannotUseProducerProfile) {
    const auto f = fourPersonFixture();
    std::vector<ActorSpec> specs;
    for (std::uint64_t number = 1; number <= f.registry.actorCount(); ++number) {
        const auto& actor = f.registry.actor(ActorId(number));
        const auto owner_key = actor.owner_person_id ? f.registry.actor(*actor.owner_person_id).key : "";
        specs.emplace_back(actor.key, actor.name, actor.kind, owner_key,
                           actor.key == "bakery" || actor.key == "merchant");
    }
    const auto retail_bakery = ActorRegistry::fromSpecs(specs);
    EXPECT_THROW(validateSettings(retail_bakery, f.settings.values()), std::invalid_argument);
}
