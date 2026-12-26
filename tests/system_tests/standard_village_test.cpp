#include <gtest/gtest.h>
#include <array>
#include <iostream>
#include <tuple>

#include "circulation/configured_village.h"
#include "circulation/standard_fixture.h"

namespace economy::circulation {
namespace {

const auto candidate = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
    / "validation/village-v1/baseline-candidate-e.json";

TEST(StandardVillageCalibration, BuildsSeparatePopulationFirmsStoresAndOpeningAssets) {
    const auto input = loadStandardVillage(candidate, 1001);
    const auto& fixture = input.fixture;
    const auto& registry = fixture.registry;
    const auto& settings = fixture.settings.values();
    EXPECT_EQ(registry.actorCount(), 114U);
    EXPECT_EQ(registry.population(), 100U);
    EXPECT_EQ(settings.producers.size(), 10U);
    EXPECT_EQ(settings.merchants.size(), 2U);
    EXPECT_EQ(fixture.opening_cash.size(), 114U);
    EXPECT_EQ(fixture.cash_total, Money(150000));
    EXPECT_EQ(fixture.settings.totalNeed(), Quantity(200));
    EXPECT_EQ(input.policy.employment_search_limit, 128U);
    EXPECT_EQ(input.policy.opening_tools.size(), 10U);
    EXPECT_EQ(input.policy.opening_jobs.size(), 100U);

    std::set<ActorId> owners;
    std::set<StoreId> stores;
    for (const auto& [worker, employers] : input.policy.opening_jobs) {
        EXPECT_LE(worker.value(), 100U);
        ASSERT_EQ(employers.size(), 1U);
        const auto employer = *employers.begin();
        EXPECT_EQ(registry.actor(employer).kind, ActorKind::Business);
        EXPECT_NE(registry.accountFor(worker).id, registry.accountFor(employer).id);
    }
    for (const auto& [key, listing] : fixture.quotes) {
        const auto owner = registry.actor(listing.seller).owner_person_id;
        ASSERT_TRUE(owner);
        EXPECT_LE(owner->value(), 12U);
        EXPECT_TRUE(owners.insert(*owner).second);
        if (listing.store) EXPECT_TRUE(stores.insert(*listing.store).second);
    }
    EXPECT_EQ(owners.size(), 12U);
    EXPECT_EQ(stores.size(), 2U);
    std::set<ToolId> tools;
    for (const auto& tool : input.policy.opening_tools) {
        EXPECT_TRUE(tools.insert(tool.id).second);
        EXPECT_TRUE(settings.producers.count(tool.owner));
        EXPECT_EQ(tool.remaining_durability, Quantity(20));
        EXPECT_EQ(tool.book_value, Money(15));
    }
}

TEST(StandardVillageCalibration, KeepsOpeningConfigurationHashSeparateFromSeed) {
    auto first = loadStandardVillage(candidate, 1001);
    auto second = loadStandardVillage(candidate, 1002);
    EXPECT_EQ(first.policy.input_hash, second.policy.input_hash);
    EXPECT_NE(first.fixture.settings.values().seed, second.fixture.settings.values().seed);
    EXPECT_EQ(first.fixture.opening_cash, second.fixture.opening_cash);
    EXPECT_EQ(first.policy.opening_jobs, second.policy.opening_jobs);
    EXPECT_THROW(loadStandardVillage(candidate.parent_path() / "absent.json", 1001), std::invalid_argument);
}

TEST(StandardVillageCalibration, FreezesTheDeclaredRecipientsAndPublicBudget) {
    const auto input = candidate.parent_path() / "baseline-candidate-g.json";
    const ConfiguredVillage village(loadStandardVillage(input, 1001));
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    village.initialize(people, businesses, government, lender, market);
    EXPECT_EQ(village.fixture().fiscal.tax_basis_points, 7000);
    EXPECT_EQ(government.daily_budget, 780);
    ASSERT_EQ(government.spending_requests.size(), 92U);
    Money total(0);
    for (const auto& request : government.spending_requests) {
        EXPECT_GE(request.recipient.value(), 9U);
        EXPECT_EQ(request.kind, SpendingKind::LifeSupport);
        EXPECT_EQ(request.amount, Money(request.recipient.value() >= 69 ? 9 : 8));
        total = total.add(request.amount);
    }
    EXPECT_EQ(total, Money(768));
}

} // namespace
// Capture the real decision traces and settlements, not a reconstructed
// allocation. Opening source, identities, quotes and capacities are shared.
struct OrderPilotResult {
    using OrderedTrade = std::tuple<unsigned, QuoteId, ActorId, ActorId, ProductId, std::int64_t, std::int64_t>;
    std::vector<ActorId> employers, seekers, buyers, eaters;
    std::vector<OrderedTrade> trades;
    std::vector<std::pair<ActorId, std::int64_t>> households;
    std::vector<std::string> decisions;
    using RawSale = std::pair<ProductId, ActorId>;
    std::map<RawSale, std::int64_t> raw_sales;
    // Paid slots, gross wages, purchased units and consumed food credit.
    std::map<ActorId, std::array<std::int64_t, 4>> distribution;
    std::optional<TradeRecord> first_wheat;
    std::int64_t paid_slots = 0, wages = 0, retail_units = 0, food = 0, fasting = 0;
    bool complete = false;
};

void runOrderPilot(const StandardVillageInput& opening, LocalOrderTrial trial, OrderPilotResult& output) {
    ConfiguredVillage village(opening);
    const auto& fixture = village.fixture();
    auto goods = std::make_shared<RuntimeGoods>(fixture.registry, village.goodsSetup(), fixture.product_labels,
                                               fixture.opening_cash, fixture.fiscal, trial);
    if (trial.active()) {
        try {
            goods->startJournal(nullptr, "village-standard");
            FAIL() << "The trial must reject standard journaling";
        } catch (const std::invalid_argument& error) {
            EXPECT_STREQ(error.what(), "local order trial cannot write a standard journal");
        }
    }
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    std::vector<TradeRoute> routes;
    village.initialize(people, businesses, government, lender, market);
    village.install(*goods);
    for (auto& person : people) person.runtime_goods = goods;
    for (auto& business : businesses) business.runtime_goods = goods;
    government.runtime_goods = lender.runtime_goods = goods;
    market.bindGoods(goods);
    ASSERT_EQ(goods->totalCash(), fixture.cash_total.value());
    ASSERT_TRUE(goods->trades().empty());
    ASSERT_TRUE(goods->audit());

    goods->beginDay(1);
    auto stages = village.prepare(1, *goods);
    auto pipeline = stages.stages();
    pipeline.funding = [&] { village.fund(1, *goods, lender); };
    pipeline.distribution = [&] { village.distribute(1, *goods); };
    ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
    village.close(stages, *goods, market);
    goods->commitDay(1);
    ASSERT_EQ(goods->ledger().lastCommittedDay(), 1u);
    ASSERT_TRUE(goods->audit());
    ASSERT_TRUE(goods->ledger().loans().empty());
    ASSERT_TRUE(goods->ledger().loanHistory().empty());
    ASSERT_TRUE(stages.employment.finished);
    ASSERT_EQ(goods->totalCash(), fixture.cash_total.value());
    auto append_unique = [](auto& output, ActorId id) {
        if (std::find(output.begin(), output.end(), id) == output.end()) output.push_back(id);
    };
    for (const auto& trace : goods->ledger().committedDecisionDay(1)) {
        output.decisions.push_back(trace.decision_id + ':' + trace.input_hash + ':' + trace.candidate_id + ':' + trace.outcome);
        if (trace.kind != DecisionTraceKind::Choice) continue;
        if (trace.time.phase == 3 && trace.decision_id.find("job-posting") != std::string::npos) {
            append_unique(output.employers, trace.actor);
        }
        if (trace.time.phase == 3 && trace.decision_id.find("job-application") != std::string::npos) {
            append_unique(output.seekers, trace.actor);
        }
        if (trace.time.phase == 8) append_unique(output.buyers, trace.actor);
        if (trace.time.phase == 9) append_unique(output.eaters, trace.actor);
    }
    for (const auto& trade : goods->trades()) {
        output.trades.emplace_back(trade.time.phase, trade.quote_id, trade.buyer, trade.seller, trade.product,
                                   trade.quantity.value(), trade.amount.value());
        if (trade.time.phase == 5 && trade.product != fixture.settings.values().products.tools) {
            output.raw_sales[{trade.product, trade.seller}] += trade.quantity.value();
            if (trade.product == fixture.settings.values().products.wheat && !output.first_wheat) {
                output.first_wheat.emplace(trade);
            }
        }
        if (trade.time.phase == 8 && trade.product == fixture.settings.values().products.bread) {
            output.retail_units += trade.quantity.value();
            output.distribution[trade.buyer][2] += trade.quantity.value();
        }
    }
    for (const auto& slot : goods->laborSlots()) {
        if (slot.paid_wage.value()) {
            output.paid_slots += slot.granted.value();
            output.distribution[slot.worker][0] += slot.granted.value();
        }
    }
    for (const auto& income : goods->incomeHistory()) {
        if (income.kind == IncomeKind::Wage) {
            output.wages += income.gross.value();
            output.distribution[income.recipient][1] += income.gross.value();
        }
    }
    for (const auto& [actor, meal] : goods->ledger().lastCommittedData().life) {
        output.households.emplace_back(actor, meal.fulfilled.value());
        output.distribution[actor][3] = meal.fulfilled.value();
        output.food += meal.fulfilled.value();
        if (!meal.fulfilled.value()) ++output.fasting;
    }
    output.complete = true;
}

TEST(StandardVillageCalibration, LocalEightCellOrderPilotUsesIndependentStagesAndPreservesSettlement) {
    const auto opening = loadStandardVillage(candidate.parent_path() / "baseline-v1.json", 42);
    std::array<OrderPilotResult, 8> cells;
    for (unsigned mode = 0; mode < cells.size(); ++mode) {
        const bool e = (mode & 4) != 0, b = (mode & 2) != 0, a = (mode & 1) != 0;
        SCOPED_TRACE(mode);
        auto& out = cells[mode];
        runOrderPilot(opening, {e, b, a}, out);
        ASSERT_TRUE(out.complete);
        ASSERT_GE(out.seekers.size(), 2u);
        ASSERT_GE(out.buyers.size(), 2u);
        ASSERT_EQ(out.eaters.size(), 100u);
        EXPECT_TRUE(std::is_sorted(out.eaters.begin(), out.eaters.end()));
        EXPECT_TRUE(e ? std::is_sorted(out.seekers.rbegin(), out.seekers.rend()) :
                        std::is_sorted(out.seekers.begin(), out.seekers.end()));
        EXPECT_TRUE(b ? std::is_sorted(out.buyers.rbegin(), out.buyers.rend()) :
                        std::is_sorted(out.buyers.begin(), out.buyers.end()));
        EXPECT_EQ(out.employers, cells[0].employers);
        if (mode & 3u) {
            EXPECT_EQ(out.seekers, cells[mode & 4u].seekers);
        }
        ASSERT_TRUE(out.first_wheat);
        EXPECT_EQ(out.first_wheat->unit_price, Money(4));
        if (a) {
            const auto& baseline = cells[mode - 1];
            ASSERT_TRUE(baseline.first_wheat);
            EXPECT_EQ(out.first_wheat->buyer, baseline.first_wheat->buyer);
            EXPECT_GT(out.first_wheat->quote_id.value(), baseline.first_wheat->quote_id.value());
        }
        if (b) {
            EXPECT_EQ(out.raw_sales, cells[mode - 2].raw_sales);
        }
        std::cout << "ORDER_PILOT," << e << b << a << ',' << out.seekers.front().value() << ','
                  << out.buyers.front().value() << ',' << out.first_wheat->seller.value() << ','
                  << out.paid_slots << ',' << out.wages << ',' << out.retail_units << ',' << out.food << ',' << out.fasting;
        for (const auto& [key, units] : out.raw_sales) {
            std::cout << ',' << key.first.value() << ':' << key.second.value() << ':' << units;
        }
        std::cout << '\n';
    }
    OrderPilotResult repeat;
    runOrderPilot(opening, {}, repeat);
    ASSERT_TRUE(repeat.complete);
    EXPECT_EQ(repeat.trades, cells[0].trades);
    EXPECT_EQ(repeat.decisions, cells[0].decisions);
    EXPECT_EQ(repeat.households, cells[0].households);
    EXPECT_EQ(repeat.raw_sales, cells[0].raw_sales);
    EXPECT_EQ(repeat.distribution, cells[0].distribution);
    for (const auto factor : {4u, 2u, 1u}) {
        for (unsigned mode = 0; mode < cells.size(); ++mode) {
            if (mode & factor) continue;
            const auto other = mode | factor;
            std::array<std::size_t, 4> changed{};
            const auto& x = cells[mode];
            const auto& y = cells[other];
            ASSERT_EQ(x.distribution.size(), 100u);
            ASSERT_EQ(y.distribution.size(), 100u);
            for (const auto& [actor, metrics] : x.distribution) {
                const auto& paired = y.distribution.at(actor);
                for (std::size_t i = 0; i < changed.size(); ++i) changed[i] += (metrics[i] != paired[i]);
            }
            std::set<OrderPilotResult::RawSale> raw_keys;
            for (const auto& row : x.raw_sales) raw_keys.insert(row.first);
            for (const auto& row : y.raw_sales) raw_keys.insert(row.first);
            const auto sold = [](const auto& cell, const auto& key) {
                const auto row = cell.raw_sales.find(key);
                return row == cell.raw_sales.end() ? 0 : row->second;
            };
            std::size_t changed_raw_sales = 0;
            for (const auto& key : raw_keys) changed_raw_sales += (sold(x, key) != sold(y, key));
            std::cout << "ORDER_PILOT_PAIR," << factor << ',' << mode << ',' << other;
            for (const auto count : changed) std::cout << ',' << count;
            std::cout << ',' << changed_raw_sales << '\n';
        }
    }
}

TEST(StandardVillageCalibration, InputTrialReversesOnlyEquivalentOffersAndKeepsAWholePriceTier) {
    const auto opening = loadStandardVillage(candidate.parent_path() / "baseline-v1.json", 42);
    const auto& fixture = opening.fixture;
    const auto buyer = fixture.registry.actorByKey("b-bakery-1").id;
    const auto& settings = fixture.settings.values();
    const auto quote = [&](unsigned number, const char* seller, ProductId product, std::int64_t price) {
        return MaterialOffer{Quote{QuoteId(number), fixture.registry.actorByKey(seller).id, product, Money(price),
                                  1, 1, TradeChannel::ProducerInput, {}}, Quantity(1)};
    };
    PlanningFacts facts{buyer, 1, 1, Money(10), Quantity(0), Quantity(0), {}, {}, {}, {
        quote(1, "b-farm-1", settings.products.wheat, 4),
        quote(2, "b-forest-1", settings.products.wood, 4),
        quote(3, "b-farm-2", settings.products.wheat, 4),
        quote(4, "b-farm-3", settings.products.wheat, 3)}};
    const auto ids = [&](bool reversed) {
        const auto offers = detail::eligibleOffers(fixture.settings, settings.producers.at(buyer), facts, reversed);
        std::vector<QuoteId> result;
        for (const auto& offer : offers) result.push_back(offer.quote.id);
        return result;
    };
    EXPECT_EQ(ids(false), (std::vector<QuoteId>{QuoteId(4), QuoteId(1), QuoteId(2), QuoteId(3)}));
    EXPECT_EQ(ids(true), (std::vector<QuoteId>{QuoteId(4), QuoteId(3), QuoteId(2), QuoteId(1)}));
}

} // namespace economy::circulation
