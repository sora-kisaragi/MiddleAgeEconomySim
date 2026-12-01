#include "core/runtime_goods.h"
#include "system/simulation.h"
#include <gtest/gtest.h>
#include <limits>

using namespace economy;
namespace {
class ToolLifecycleTest : public ::testing::Test {
protected:
    ActorRegistry registry = ActorRegistry::fromSpecs({
        {"owner", "owner", ActorKind::Person}, {"buyer", "buyer", ActorKind::Person},
        {"shop", "shop", ActorKind::Business,"owner",true},
        {"government", "government", ActorKind::Government},
        {"lender", "lender", ActorKind::Lender}});
    ActorId owner = registry.actorByKey("owner").id;
    ActorId buyer = registry.actorByKey("buyer").id;
    ActorId shop = registry.actorByKey("shop").id;
    ProductId tool_product{1}, wood{2};
    GoodsSetup setup() const {
        GoodsSetup s;
        s.products = {tool_product, wood};
        s.food_units.emplace(wood,Quantity(1));
        s.tool_products.emplace(tool_product, ToolDefinition{Quantity(3)});
        s.tools.push_back({ToolId(7), shop, tool_product,Quantity(3),Quantity(3),Money(11)});
        s.balances.emplace(std::make_pair(shop,wood),Quantity(4));
        s.labor.emplace(shop,Quantity(2));
        s.worker_capacity.emplace(owner,Quantity(2));
        s.recipes.emplace("tool",ProcessingRecipe{{{wood,Quantity(2)}},{{tool_product,Quantity(1)}},Quantity(1)});
        return s;
    }
    ToolCommand operation(std::uint64_t id, std::uint64_t version, ToolAction action,
                          ActorId actor, ToolId tool = ToolId(7), std::int64_t wear = 0) const {
        return {CommandId(id),std::string(64,'a'),version,GameTime(1,6,id),actor,
            actor == shop ? owner : actor,tool,action,Quantity(wear)};
    }
    TradeCommand purchase(SettlementService& service, std::uint64_t id, std::uint64_t version, std::int64_t cost = 10) const {
        const auto quote=service.publishQuote(shop,tool_product,Money(cost),1,1,TradeChannel::Retail,registry.storeFor(shop));
        return {CommandId(id),std::string(64,'a'),version,GameTime(1,6,id),buyer,buyer,
            quote.id,quote.price_version,Quantity(1),Money(cost),false};
    }
};
}

TEST_F(ToolLifecycleTest, SaleEquipmentWearAndBreakPreserveIdentityAndDisposeExactlyOnce) {
    SettlementService s(registry,{{registry.accountFor(buyer).id,Money(100)}},{},setup());
    const auto sale = purchase(s,1,0);
    ASSERT_EQ(s.execute(sale).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.tool(ToolId(7)).owner,buyer);
    EXPECT_EQ(s.tool(ToolId(7)).remaining_durability,Quantity(3));
    EXPECT_EQ(s.balance(registry.accountFor(buyer).id),Money(90));
    EXPECT_EQ(s.balance(registry.accountFor(shop).id),Money(10));
    EXPECT_EQ(s.toolBookValue(buyer,tool_product),Money(10));
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(0));
    EXPECT_EQ(s.goodsBalance(buyer,tool_product),Quantity(1));
    ASSERT_EQ(s.execute(operation(2,1,ToolAction::Equip,buyer)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.goodsBalance(buyer,tool_product),Quantity(1));
    ASSERT_EQ(s.execute(operation(3,2,ToolAction::Wear,buyer,ToolId(7),1)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(operation(4,3,ToolAction::Store,buyer)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(operation(5,4,ToolAction::Equip,buyer)).status,SettlementStatus::Succeeded);
    const auto breaking = operation(6,5,ToolAction::Wear,buyer,ToolId(7),2);
    ASSERT_EQ(s.execute(breaking).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(breaking).version_after,6U);
    EXPECT_EQ(s.execute(operation(7,6,ToolAction::Wear,buyer,ToolId(7),1)).reason,SettlementReason::ToolUnavailable);
    EXPECT_EQ(s.goodsBalance(buyer,tool_product),Quantity(0));
    EXPECT_EQ(s.tool(ToolId(7)).state,ToolState::Disposed);
    EXPECT_EQ(s.toolBookValue(buyer,tool_product),Money(0));
    EXPECT_EQ(s.tools().size(),1U);
    int broken = 0, disposed = 0;
    for (const auto& e : s.toolHistory()) if (e.kind == ToolEntryKind::Broken) ++broken;
    for (const auto& e : s.goodsHistory()) if (e.kind == GoodsEntryKind::Disposal) ++disposed;
    EXPECT_EQ(broken,1); EXPECT_EQ(disposed,1);
    EXPECT_EQ(s.totalCash(),Money(100));
}

TEST_F(ToolLifecycleTest, UsedAndEquippedToolsCannotBeSoldAndFailuresLeaveCashOwnershipAndHistoryIntact) {
    for (bool worn : {false,true}) {
        SettlementService s(registry,{{registry.accountFor(buyer).id,Money(100)}},{},setup());
        ASSERT_EQ(s.execute(operation(1,0,ToolAction::Equip,shop)).status,SettlementStatus::Succeeded);
        if (worn) {
            ASSERT_EQ(s.execute(operation(2,1,ToolAction::Wear,shop,ToolId(7),1)).status,SettlementStatus::Succeeded);
            ASSERT_EQ(s.execute(operation(3,2,ToolAction::Store,shop)).status,SettlementStatus::Succeeded);
        }
        const auto before = s.toolHistory().size();
        auto c=purchase(s,4,s.stateVersion());
        EXPECT_EQ(s.execute(c).reason,SettlementReason::UsedTool);
        EXPECT_EQ(s.execute(c).reason,SettlementReason::UsedTool);
        EXPECT_EQ(s.tool(ToolId(7)).owner,shop);
        EXPECT_EQ(s.balance(registry.accountFor(buyer).id),Money(100));
        EXPECT_EQ(s.balance(registry.accountFor(shop).id),Money(0));
        EXPECT_EQ(s.toolHistory().size(),before);
        EXPECT_TRUE(s.goodsHistory().empty());
    }
}

TEST_F(ToolLifecycleTest, ExceptionsNeverPublishCashToolsHistoriesOrCommandResults) {
    for (auto stage : {SettlementStage::AfterInput,SettlementStage::AfterDebit,
                       SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool fail = true;
        SettlementService s(registry,{{registry.accountFor(buyer).id,Money(100)}},
            [&](SettlementStage point){if (fail && stage == point) throw std::bad_alloc();},setup());
        auto c = purchase(s,1,0);
        EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.tool(ToolId(7)).owner,shop);
        EXPECT_EQ(s.toolBookValue(shop,tool_product),Money(11));
        EXPECT_EQ(s.balance(registry.accountFor(buyer).id),Money(100));
        EXPECT_EQ(s.stateVersion(),0U); EXPECT_EQ(s.processedCount(),0U);
        EXPECT_TRUE(s.goodsHistory().empty()); EXPECT_TRUE(s.toolHistory().empty());
        fail = false;
        EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
        EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
        EXPECT_EQ(s.toolHistory().size(),1U);
    }
}

TEST_F(ToolLifecycleTest, ValidatesOwnershipTransitionsReferencesAndSharedCommandIdentity) {
    SettlementService s(registry,{}, {},setup());
    EXPECT_EQ(s.execute(operation(1,0,ToolAction::Equip,buyer)).reason,SettlementReason::Unauthorized);
    EXPECT_EQ(s.execute(operation(2,0,ToolAction::Wear,shop,ToolId(7),1)).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.execute(operation(3,0,ToolAction::Equip,shop,ToolId(99))).reason,SettlementReason::InvalidReference);
    EXPECT_EQ(s.execute(operation(4,0,static_cast<ToolAction>(99),shop)).reason,SettlementReason::InvalidRequest);
    auto equip=operation(5,0,ToolAction::Equip,shop);
    ASSERT_EQ(s.execute(equip).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(operation(6,1,ToolAction::Wear,shop,ToolId(7),4)).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.execute(operation(7,1,ToolAction::Wear,shop)).reason,SettlementReason::InvalidRequest);
    equip.wear=Quantity(1);
    EXPECT_EQ(s.execute(equip).reason,SettlementReason::IdConflict);
    EXPECT_EQ(s.execute(purchase(s,5,0)).reason,SettlementReason::IdConflict);
    EXPECT_EQ(s.tool(ToolId(7)).remaining_durability,Quantity(3));
    EXPECT_EQ(s.toolHistory().size(),1U);
}

TEST_F(ToolLifecycleTest, RejectsDuplicateIndependentBalancesMalformedToolsAndFungibleToolConsumption) {
    auto config=setup(); config.balances.emplace(std::make_pair(shop,tool_product),Quantity(1));
    EXPECT_THROW((SettlementService(registry,{}, {},config)),std::invalid_argument);
    config=setup(); config.tools.push_back(config.tools[0]);
    EXPECT_THROW((SettlementService(registry,{}, {},config)),std::invalid_argument);
    config=setup(); config.tools[0].remaining_durability=Quantity(4);
    EXPECT_THROW((SettlementService(registry,{}, {},config)),std::invalid_argument);
    config=setup(); config.tools[0].state=ToolState::Disposed;
    EXPECT_THROW((SettlementService(registry,{}, {},config)),std::invalid_argument);
    config=setup(); config.recipes.at("tool").inputs.emplace(tool_product,Quantity(1));
    EXPECT_THROW((SettlementService(registry,{}, {},config)),std::invalid_argument);
    SettlementService s(registry,{}, {},setup());
    GoodsFlowCommand c{CommandId(1),std::string(64,'a'),0,GameTime(1,6,1),shop,owner,
        GoodsFlowKind::Consumption,tool_product,Quantity(1),{}};
    EXPECT_EQ(s.execute(c).reason,SettlementReason::InvalidRequest);
    c.command_id=CommandId(2); c.kind=GoodsFlowKind::Disposal;
    EXPECT_EQ(s.execute(c).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(1));
}

TEST_F(ToolLifecycleTest, ProductionProcessingAndTransfersUseTheSameToolIdsAndGoodsHistory) {
    const auto recipient=registry.addBusiness("recipient","recipient",owner,false);
    SettlementService s(registry,{}, {},setup());
    GoodsProcessingCommand c{CommandId(1),std::string(64,'a'),0,GameTime(1,6,1),shop,owner,"tool",Quantity(2)};
    ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.goodsBalance(shop,wood),Quantity(0));
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(3));
    EXPECT_EQ(s.tools()[1].id,ToolId(8)); EXPECT_EQ(s.tools()[2].id,ToolId(9));
    for (const auto& entry : s.toolHistory()) {
        EXPECT_EQ(entry.kind,ToolEntryKind::Created);
        EXPECT_EQ(entry.durability_before,Quantity(0));
        EXPECT_EQ(entry.durability_after,Quantity(3));
    }
    GoodsFlowCommand transfer{CommandId(2),std::string(64,'a'),1,GameTime(1,6,2),shop,owner,
        GoodsFlowKind::Transfer,tool_product,Quantity(2),recipient};
    ASSERT_EQ(s.execute(transfer).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.tool(ToolId(7)).owner,recipient); EXPECT_EQ(s.tool(ToolId(8)).owner,recipient);
    EXPECT_EQ(s.tool(ToolId(7)).remaining_durability,Quantity(3));
    EXPECT_EQ(s.toolBookValue(recipient,tool_product),Money(11));
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(1));
    EXPECT_EQ(s.goodsBalance(recipient,tool_product),Quantity(2));
    EXPECT_EQ(s.execute(transfer).version_after,2U);
    EXPECT_EQ(s.toolHistory().size(),4U);
}

TEST_F(ToolLifecycleTest, RuntimeAdapterUsesRealDailyProductionAndMarketWithDerivedToolCounts) {
    auto config=setup();config.labor.clear();config.worker_capacity.clear();
    auto runtime=std::make_shared<RuntimeGoods>(registry,config,
        std::map<std::string,ProductId>{{"道具",tool_product},{"小麦",wood}},
        std::map<AccountId,Money>{{registry.accountFor(buyer).id,Money(100)}});
    std::vector<Person> people(2); people[0].id=buyer; people[0].runtime_goods=runtime;
    people[0].daily_income=0;people[1].id=owner;people[1].runtime_goods=runtime;people[1].daily_income=0;
    std::vector<Business> businesses(1); businesses[0].id=shop; businesses[0].runtime_goods=runtime;
    businesses[0].product="道具"; businesses[0].daily_production=1; businesses[0].price=10;
    Government government; government.id=registry.actorByKey("government").id; government.runtime_goods=runtime;
    LoanProvider lender; lender.id=registry.actorByKey("lender").id; lender.runtime_goods=runtime;
    Market market; market.bindGoods(runtime); std::vector<TradeRoute> routes;
    ASSERT_TRUE(simulateDay(people,businesses,market,government,lender,routes));
    EXPECT_EQ(businesses[0].goodsStock(),2);
    EXPECT_EQ(runtime->tools().size(),2U);
    runtime->beginDay(); // explicit API interaction on the next day after day-end close
    ASSERT_TRUE(market.transact(&people[0],&businesses[0],"道具",1));
    EXPECT_EQ(runtime->tools()[0].owner,buyer);
    EXPECT_EQ(runtime->balance(buyer,"道具"),1);
    EXPECT_EQ(runtime->balance(shop,"道具"),1);
    EXPECT_TRUE(runtime->operateTool(buyer,ToolId(7),ToolAction::Equip));
    EXPECT_TRUE(runtime->operateTool(buyer,ToolId(7),ToolAction::Wear,3));
    EXPECT_EQ(runtime->balance(buyer,"道具"),0);
    EXPECT_TRUE(runtime->audit()); EXPECT_EQ(runtime->totalCash(),100);
}

TEST_F(ToolLifecycleTest, CreationExhaustionAndInsufficientFundsNeverPublishPartialState) {
    auto config=setup(); config.tools[0].id=ToolId(std::numeric_limits<std::int64_t>::max());
    SettlementService s(registry,{{registry.accountFor(buyer).id,Money(5)}},{},config);
    EXPECT_EQ(s.execute(purchase(s,1,0)).reason,SettlementReason::InsufficientFunds);
    GoodsProcessingCommand create{CommandId(2),std::string(64,'a'),0,GameTime(1,6,2),shop,owner,"tool",Quantity(1)};
    EXPECT_EQ(s.execute(create).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(s.availableLabor(shop),Quantity(2));
    EXPECT_EQ(s.goodsBalance(shop,wood),Quantity(4));
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(1));
    EXPECT_EQ(s.totalCash(),Money(5));
    EXPECT_TRUE(s.goodsHistory().empty()); EXPECT_TRUE(s.toolHistory().empty());
}

TEST_F(ToolLifecycleTest, BreakExceptionPreservesDurabilityAndRetriesDisposeOnlyOnce) {
    bool fail=false;
    SettlementService s(registry,{},[&](SettlementStage stage){
        if (fail && stage==SettlementStage::BeforePublish) throw std::bad_alloc();
    },setup());
    ASSERT_EQ(s.execute(operation(1,0,ToolAction::Equip,shop)).status,SettlementStatus::Succeeded);
    const auto c=operation(2,1,ToolAction::Wear,shop,ToolId(7),3);
    fail=true;
    EXPECT_THROW(s.execute(c),std::bad_alloc);
    EXPECT_EQ(s.tool(ToolId(7)).remaining_durability,Quantity(3));
    EXPECT_EQ(s.goodsBalance(shop,tool_product),Quantity(1));
    EXPECT_EQ(s.toolBookValue(shop,tool_product),Money(11));
    EXPECT_EQ(s.toolHistory().size(),1U); EXPECT_TRUE(s.goodsHistory().empty());
    EXPECT_EQ(s.processedCount(),1U); EXPECT_EQ(s.stateVersion(),1U);
    fail=false;
    ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.toolHistory().size(),3U); EXPECT_EQ(s.goodsHistory().size(),1U);
}
