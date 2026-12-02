#include "core/product_catalog.h"
#include "system/runtime_timeline.h"
#include "system/simulation.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <sstream>
#include <type_traits>

using namespace economy;

static_assert(!std::is_convertible<TimelineEventId, EventId>::value,
              "diagnostic events and settlement events have different identities");

namespace {

std::string captureRuntimeIdentity(bool reverse_input) {
    constexpr std::uint64_t seed = 41;
    std::vector<ActorSpec> specs{
        {"home:one", "owner", ActorKind::Person},
        {"home:two", "owner", ActorKind::Person},
        {"shop:farm", "shop", ActorKind::Business, "home:one", true},
        {"shop:tools", "shop", ActorKind::Business, "home:two", true},
        {"government", "government", ActorKind::Government},
        {"lender", "lender", ActorKind::Lender}};
    std::vector<ProductSpec> product_specs{{"wheat", "小麦"}, {"tools", "道具"}};
    if (reverse_input) {
        std::reverse(specs.begin(), specs.end());
        std::reverse(product_specs.begin(), product_specs.end());
        for (auto& spec : specs) spec.name += " renamed";
    }
    auto registry = std::make_shared<ActorRegistry>(ActorRegistry::fromSpecs(specs, seed));
    const auto products = bindProductIds(product_specs);
    const auto wheat = products.at("小麦");
    const auto tools_product = products.at("道具");
    const auto actor = [&](const std::string& key) { return registry->actorByKey(key).id; };
    GoodsSetup setup;
    setup.products = {wheat, tools_product};
    setup.food_units.emplace(wheat, Quantity(1));
    setup.tool_products.emplace(tools_product, ToolDefinition{Quantity(20)});
    const std::map<AccountId, Money> cash{{registry->accountFor(actor("lender")).id, Money(300)}};
    auto runtime = std::make_shared<RuntimeGoods>(registry, setup, products, cash);
    std::vector<Person> people(2);
    people[0].id = actor("home:one");
    people[1].id = actor("home:two");
    for (auto& person : people) {
        person.daily_income = 0;
        person.runtime_goods = runtime;
    }
    std::vector<Business> businesses(2);
    businesses[0].id = actor("shop:farm");
    businesses[0].product = "小麦";
    businesses[0].daily_production = 2;
    businesses[1].id = actor("shop:tools");
    businesses[1].product = "道具";
    businesses[1].daily_production = 1;
    for (auto& business : businesses) {
        business.price = 10;
        business.runtime_goods = runtime;
    }
    if (reverse_input) {
        std::reverse(people.begin(), people.end());
        std::reverse(businesses.begin(), businesses.end());
    }
    Government government;
    government.id = actor("government");
    government.runtime_goods = runtime;
    LoanProvider lender;
    lender.id = actor("lender");
    lender.runtime_goods = runtime;
    Market market;
    market.bindGoods(runtime);
    std::vector<TradeRoute> routes;

    std::ostringstream result;
    std::vector<ActorId> actor_ids;
    for (const auto& spec : specs) actor_ids.push_back(actor(spec.key));
    auto stable_specs = specs;
    std::sort(stable_specs.begin(), stable_specs.end(),
              [](const auto& left, const auto& right) { return left.key < right.key; });
    for (const auto& spec : stable_specs) {
        const auto id = actor(spec.key);
        result << spec.key << ':' << id.value() << ':' << registry->accountFor(id).id.value();
        if (spec.retail_store) result << ':' << registry->storeFor(id).value();
        result << '\n';
    }
    result << wheat.value() << ':' << tools_product.value() << '\n';
    RuntimeTimeline timeline(result, actor_ids);
    for (std::uint64_t day = 1; day <= 2; ++day) {
        timeline.beginDay(day);
        if (!simulateDay(people, businesses, market, government, lender, routes, &timeline)) {
            ADD_FAILURE() << "Real daily runtime failed on day " << day;
            return {};
        }
        timeline.completeDay(day);
    }
    EXPECT_TRUE(runtime->audit());
    EXPECT_EQ(runtime->totalCash(), 300);

    const auto trades = runtime->trades();
    const auto orders = runtime->orderHistory();
    const auto loans = runtime->loanHistory();
    const auto tools = runtime->toolHistory();
    if (trades.empty() || orders.empty() || loans.empty() || tools.empty()) {
        ADD_FAILURE() << "Identity fixture missed a trade, order, loan or tool event";
        return {};
    }
    std::map<CommandId, GameTime> commands;
    const auto record = [&](CommandId id, const GameTime& time) {
        const auto [it, inserted] = commands.emplace(id, time);
        if (!inserted) EXPECT_EQ(it->second, time);
        result << id.value() << ':' << time.day << ':' << static_cast<unsigned>(time.phase)
               << ':' << time.sequence_in_day << ':';
    };
    for (const auto& row : trades) {
        record(row.command_id, row.time);
        result << row.id.value() << ':' << row.quote_id.value() << ':' << row.product.value()
               << ':' << row.buyer.value() << ':' << row.seller.value() << '\n';
    }
    for (const auto& row : orders) {
        record(row.event.command_id, row.event.time);
        result << row.event.intent_id.value() << ':' << row.event.order_id.value() << '\n';
    }
    for (const auto& row : loans) {
        record(row.command_id, row.time);
        result << row.loan_id.value() << '\n';
    }
    for (const auto& row : tools) {
        record(row.command_id, row.time);
        result << row.tool_id.value() << ':' << row.owner_after.value() << '\n';
    }
    std::optional<GameTime> previous;
    for (const auto& entry : commands) {
        if (previous) EXPECT_LT(*previous, entry.second);
        previous.emplace(entry.second);
    }
    return result.str();
}

} // namespace

TEST(RuntimeIdentityTest, RuntimeIdsAndTimesSurviveReorderedAndRenamedActorInputs) {
    const auto normal = captureRuntimeIdentity(false);
    const auto reordered = captureRuntimeIdentity(true);
    EXPECT_FALSE(normal.empty());
    EXPECT_EQ(normal, reordered);
}

TEST(RuntimeIdentityTest, ProductAliasesDoNotDetermineIds) {
    const auto before = bindProductIds({{"wheat", "z wheat"}, {"bread", "a bread"}});
    const auto after = bindProductIds({{"bread", "z loaf"}, {"wheat", "a grain"}});
    EXPECT_EQ(before.at("z wheat"), after.at("a grain"));
    EXPECT_EQ(before.at("a bread"), after.at("z loaf"));
    EXPECT_NE(before.at("z wheat"), before.at("a bread"));
    EXPECT_THROW(bindProductIds({{"wheat", "a"}, {"bread", "a"}}), std::invalid_argument);
    EXPECT_THROW(bindProductIds({{"wheat", "a"}, {"wheat", "b"}}), std::invalid_argument);
    EXPECT_THROW(bindProductIds({{"wheat", ""}}), std::invalid_argument);
}
