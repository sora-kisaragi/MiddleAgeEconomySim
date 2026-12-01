#include "system/simulation.h"
#include "decision/command_gateway.h"
#include <gtest/gtest.h>

using namespace economy;
namespace {
class PurchaseIntentTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({
        {"home","home",ActorKind::Person},{"other","other",ActorKind::Person},
        {"shopA","shopA",ActorKind::Business,"home",true},{"shopB","shopB",ActorKind::Business,"other",true},
        {"government","government",ActorKind::Government},{"lender","lender",ActorKind::Lender}});
    ActorId home=registry.actorByKey("home").id,a=registry.actorByKey("shopA").id,b=registry.actorByKey("shopB").id;
    ProductId wheat{1},bread{2};std::uint64_t next=0;
    GoodsSetup setup(std::int64_t bread_stock=5,std::int64_t wheat_stock=5) {
        GoodsSetup s;s.products={wheat,bread};s.food_units={{wheat,Quantity(1)},{bread,Quantity(2)}};
        s.balances.emplace(std::make_pair(a,bread),Quantity(bread_stock));
        s.balances.emplace(std::make_pair(b,wheat),Quantity(wheat_stock));return s;
    }
    Quote quote(SettlementService& s,ActorId seller,ProductId product,std::int64_t price) {
        return s.publishQuote(seller,product,Money(price),1,1,TradeChannel::Retail,registry.storeFor(seller));
    }
    FoodIntentCommand opening(SettlementService& s,std::int64_t need=3,std::int64_t budget=15,std::int64_t units=3) {
        const auto id=++next;
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),home,home,
            Quantity(need),Money(budget),Quantity(units)};
    }
    IntentId open(SettlementService& s,std::int64_t need=3,std::int64_t budget=15,std::int64_t units=3) {
        const auto result=s.execute(opening(s,need,budget,units));
        if(!result.intent_id) throw std::runtime_error("fixture intent rejected");
        return *result.intent_id;
    }
    PurchaseOrderCommand request(SettlementService& s,IntentId intent,const Quote& q,std::int64_t qty=1,
                                 std::int64_t cap=100,bool partial=false) {
        const auto id=++next;
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),home,home,
            q.id,q.price_version,Quantity(qty),Money(cap),partial,intent,s.intent(intent).revision};
    }
    CancelPurchaseOrderCommand cancel(SettlementService& s,OrderId order) {
        const auto id=++next;
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),home,home,order};
    }
};
}

TEST_F(PurchaseIntentTest, BreadAndWheatShareNeedBudgetAndDoNotRepeatOnResendOrNewStoreAttempt) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},{},setup());
    const auto qb=quote(s,a,bread,10),qw=quote(s,b,wheat,5);const auto id=open(s);
    const auto first=s.execute(request(s,id,qb));ASSERT_EQ(first.status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.intent(id).remainingNeed(),Quantity(1));EXPECT_EQ(s.intent(id).remainingBudget(),Money(5));
    auto last=request(s,id,qw);const auto result=s.execute(last);ASSERT_EQ(result.status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.intent(id).fulfilled,Quantity(3));EXPECT_EQ(s.intent(id).spent,Money(15));
    EXPECT_EQ(s.intent(id).purchased_units,Quantity(2));EXPECT_EQ(s.goodsBalance(home,bread),Quantity(1));
    EXPECT_EQ(s.goodsBalance(home,wheat),Quantity(1));EXPECT_EQ(s.foodDemand(id),Quantity(3));
    EXPECT_EQ(s.productDemand(bread,1),Quantity(1));EXPECT_EQ(s.productDemand(wheat,1),Quantity(1));
    EXPECT_EQ(s.execute(last).order_id,result.order_id);EXPECT_EQ(s.trades().size(),2U);
    EXPECT_EQ(s.execute(request(s,id,qb)).reason,SettlementReason::IntentLimit);
    EXPECT_EQ(s.intent(id).spent,Money(15));EXPECT_EQ(s.trades().size(),2U);
    EXPECT_EQ(s.trades()[1].intent_id,id);EXPECT_EQ(s.trades()[1].order_id,result.order_id);
}

TEST_F(PurchaseIntentTest, ReplanningReplacesUnfilledAlternativeDemandAcrossStoresInsteadOfAddingBoth) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(30)}},{},setup(0,0));
    const auto qb=quote(s,a,bread,10),qw=quote(s,b,wheat,5);const auto id=open(s,3,30);
    const auto first=s.execute(request(s,id,qb,2));ASSERT_EQ(first.reason,SettlementReason::InsufficientGoods);
    EXPECT_EQ(s.foodDemand(id),Quantity(3));EXPECT_EQ(s.productDemand(bread,1),Quantity(2));
    auto second=request(s,id,qw,3);const auto result=s.execute(second);ASSERT_EQ(result.reason,SettlementReason::InsufficientGoods);
    EXPECT_EQ(s.foodDemand(id),Quantity(3));EXPECT_EQ(s.productDemand(bread,1),Quantity(0));
    EXPECT_EQ(s.productDemand(wheat,1),Quantity(3));EXPECT_EQ(s.order(*first.order_id).state,PurchaseOrderState::Replaced);
    const auto events=s.orderHistory().size();EXPECT_EQ(s.execute(second).order_id,result.order_id);
    EXPECT_EQ(s.orderHistory().size(),events);EXPECT_EQ(s.intent(id).required_purchase,Quantity(3));
    EXPECT_EQ(s.intent(id).spent,Money(0));EXPECT_EQ(s.trades().size(),0U);
}

TEST_F(PurchaseIntentTest, LastIndivisibleBreadMovesWholeButCreditsOnlyRemainingNeed) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(10)}},{},setup());
    const auto q=quote(s,a,bread,10);const auto id=open(s,1,10,1);
    ASSERT_EQ(s.execute(request(s,id,q)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.goodsBalance(home,bread),Quantity(1));EXPECT_EQ(s.goodsBalance(a,bread),Quantity(4));
    EXPECT_EQ(s.intent(id).fulfilled,Quantity(1));EXPECT_EQ(s.foodDemand(id),Quantity(1));
    EXPECT_EQ(s.intent(id).remainingNeed(),Quantity(0));
    EXPECT_EQ(s.execute(request(s,id,q)).reason,SettlementReason::IntentLimit);
}

TEST_F(PurchaseIntentTest, HeldFoodAndDuplicateOpenCannotResetOrEnlargeTheDailyNeed) {
    auto config=setup();config.balances.emplace(std::make_pair(home,bread),Quantity(1));
    SettlementService s(registry,{{registry.accountFor(home).id,Money(5)}},{},config);
    const auto q=quote(s,b,wheat,5);const auto id=open(s,3,5,1);
    EXPECT_EQ(s.intent(id).held_credit,Quantity(2));EXPECT_EQ(s.intent(id).required_purchase,Quantity(1));
    ASSERT_EQ(s.execute(request(s,id,q)).status,SettlementStatus::Succeeded);
    const auto duplicate=s.execute(opening(s,3,5,1));EXPECT_EQ(duplicate.intent_id,id);
    EXPECT_EQ(s.intent(id).remainingNeed(),Quantity(0));EXPECT_EQ(s.intent(id).spent,Money(5));
    EXPECT_EQ(s.execute(opening(s,4,5,1)).reason,SettlementReason::IntentLimit);
    EXPECT_EQ(s.foodDemand(id),Quantity(1));
}

TEST_F(PurchaseIntentTest, CancelOnlyUnfilledRemainderAndReplanWithRemainingBudget) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},{},setup(0,1));
    const auto q=quote(s,b,wheat,5);const auto id=open(s);
    const auto first=s.execute(request(s,id,q,3,15,true));ASSERT_EQ(first.status,SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(first.filled_quantity,Quantity(1));EXPECT_EQ(s.foodDemand(id),Quantity(3));
    auto c=cancel(s,*first.order_id);ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.order(*first.order_id).cancelled_quantity,Quantity(2));EXPECT_EQ(s.foodDemand(id),Quantity(1));
    EXPECT_EQ(s.intent(id).spent,Money(5));EXPECT_EQ(s.goodsBalance(home,wheat),Quantity(1));
    EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(10));EXPECT_EQ(s.trades().size(),1U);
    EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(cancel(s,*first.order_id)).reason,SettlementReason::OrderClosed);
}

TEST_F(PurchaseIntentTest, FilledOrdersCannotRefundSpentMoneyAndUnitLimitRemainsBinding) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(30)}},{},setup());
    const auto q=quote(s,a,bread,10);const auto id=open(s,3,30,1);
    EXPECT_EQ(s.execute(request(s,id,q,2)).reason,SettlementReason::IntentLimit);
    const auto result=s.execute(request(s,id,q,1));ASSERT_EQ(result.status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(cancel(s,*result.order_id)).reason,SettlementReason::OrderClosed);
    EXPECT_EQ(s.intent(id).spent,Money(10));EXPECT_EQ(s.intent(id).remainingUnits(),Quantity(0));
    EXPECT_EQ(s.execute(request(s,id,q)).reason,SettlementReason::IntentLimit);
    EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(20));
}

TEST_F(PurchaseIntentTest, StaleIntentAndGenericTradeCannotBypassAnExistingFoodNeed) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},{},setup(0,0));
    const auto q=quote(s,b,wheat,5);const auto id=open(s);
    auto stale=request(s,id,q,3);const auto old_revision=stale.intent_version;
    ASSERT_EQ(s.execute(stale).reason,SettlementReason::InsufficientGoods);
    stale.command_id=CommandId(++next); // same old revision, distinct attempt
    EXPECT_EQ(s.execute(stale).reason,SettlementReason::StaleIntent);
    EXPECT_GT(s.intent(id).revision,old_revision);EXPECT_EQ(s.foodDemand(id),Quantity(3));
    const auto n=++next;TradeCommand raw{CommandId(n),std::string(64,'a'),s.stateVersion(),GameTime(1,6,n),
        home,home,q.id,q.price_version,Quantity(1),Money(5),false};
    EXPECT_EQ(s.execute(raw).reason,SettlementReason::IntentRequired);
    EXPECT_EQ(s.productDemand(wheat,1),Quantity(3));
    const auto attempt=++next;
    EXPECT_EQ(s.execute(ProductIntentCommand{CommandId(attempt),std::string(64,'a'),s.stateVersion(),GameTime(1,6,attempt),
        home,home,Quantity(100),Money(15),Quantity(100),wheat}).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.intent(id).required_purchase,Quantity(3));
}

TEST_F(PurchaseIntentTest, AssetAndIntentBudgetsRollbackTogetherAtEveryTradeFaultBoundary) {
    for(auto stage:{SettlementStage::AfterInput,SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool fail=false;SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},
            [&](SettlementStage point){if(fail&&point==stage)throw std::bad_alloc();},setup());
        const auto q=quote(s,b,wheat,5);const auto id=open(s);auto c=request(s,id,q,1);
        const auto version=s.stateVersion(),processed=s.processedCount();fail=true;
        EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(15));EXPECT_EQ(s.intent(id).spent,Money(0));
        EXPECT_EQ(s.intent(id).fulfilled,Quantity(0));EXPECT_EQ(s.intent(id).revision,1U);
        EXPECT_EQ(s.stateVersion(),version);EXPECT_EQ(s.processedCount(),processed);EXPECT_TRUE(s.orderHistory().empty());
        fail=false;const auto r=s.execute(c);ASSERT_EQ(r.status,SettlementStatus::Succeeded);
        EXPECT_EQ(r.order_id,OrderId(1));EXPECT_EQ(s.execute(c).order_id,r.order_id);EXPECT_EQ(s.trades().size(),1U);
    }
}

TEST_F(PurchaseIntentTest, RejectedPlanAndCancellationPublicationFailuresNeverLeakDemandOrRevision) {
    bool fail=false;SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},
        [&](SettlementStage point){if(fail&&point==SettlementStage::BeforePublish)throw std::bad_alloc();},setup(0,0));
    const auto q=quote(s,b,wheat,5);const auto id=open(s);auto c=request(s,id,q,3);fail=true;
    EXPECT_THROW(s.execute(c),std::bad_alloc);EXPECT_EQ(s.foodDemand(id),Quantity(0));EXPECT_EQ(s.intent(id).revision,1U);
    EXPECT_TRUE(s.orderHistory().empty());fail=false;const auto result=s.execute(c);
    ASSERT_EQ(result.reason,SettlementReason::InsufficientGoods);EXPECT_EQ(s.foodDemand(id),Quantity(3));
    auto cancellation=cancel(s,*result.order_id);fail=true;
    EXPECT_THROW(s.execute(cancellation),std::bad_alloc);EXPECT_EQ(s.foodDemand(id),Quantity(3));
    EXPECT_EQ(s.order(*result.order_id).state,PurchaseOrderState::Rejected);
    fail=false;EXPECT_EQ(s.execute(cancellation).status,SettlementStatus::Succeeded);EXPECT_EQ(s.foodDemand(id),Quantity(0));
}

TEST_F(PurchaseIntentTest, PreparedDecisionOrderCrossesGatewayIntoTheSameBoundedSettlement) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},{},setup());
    const auto q=quote(s,b,wheat,5);const auto id=open(s);
    const std::string hash(64,'a');const auto sequence=next+1;
    DecisionRequest req("run-i","food-i",hash,home,home,GameTime(1,8,sequence),s.stateVersion(),
        {{"pass",PassAction{"NO_ACTION"}},{"buy",PlaceOrderAction{id,q.id,Quantity(1),Money(5),false}}});
    DecisionResponse response{"decision.v1","food-i",hash,"buy",ReasonCode::FoodPriority};
    const auto prepared=CommandGateway::prepareOrder(registry,req,response,"run-i","run-i",home,home,
        s.stateVersion(),[&]{return CommandId(++next);});ASSERT_TRUE(prepared);
    const auto result=CommandGateway::submitOrder(s,*prepared,s.intent(id).revision,q.price_version);
    EXPECT_EQ(result.status,SettlementStatus::Succeeded);EXPECT_EQ(s.intent(id).spent,Money(5));
    EXPECT_EQ(s.goodsBalance(home,wheat),Quantity(1));EXPECT_EQ(s.trades().back().intent_id,id);
}

TEST_F(PurchaseIntentTest, MarketObservesReplacementAndCancellationWithoutAlternativeDemandInflation) {
    auto runtime=std::make_shared<RuntimeGoods>(registry,setup(0,0),std::map<std::string,ProductId>{{"bread",bread},{"wheat",wheat}},
        std::map<AccountId,Money>{{registry.accountFor(home).id,Money(30)}});runtime->beginDay();
    ASSERT_TRUE(runtime->startLaborDay({{home,Quantity(1)},{registry.actorByKey("other").id,Quantity(1)}}));
    Person buyer;buyer.id=home;buyer.runtime_goods=runtime;
    Business sellerA,sellerB;sellerA.id=a;sellerA.product="bread";sellerA.runtime_goods=runtime;
    sellerB.id=b;sellerB.product="wheat";sellerB.runtime_goods=runtime;
    Market market;market.bindGoods(runtime);market.registerProduct("bread",10);market.registerProduct("wheat",5);
    market.publishQuote(sellerA,"bread",10,TradeChannel::Retail,1);market.publishQuote(sellerB,"wheat",5,TradeChannel::Retail,1);
    const auto opened=runtime->openFoodIntent(home,3,30,3);ASSERT_TRUE(opened.intent_id);
    auto first=market.placeOrder(&buyer,&sellerA,*opened.intent_id,"bread",2);ASSERT_TRUE(first);
    auto second=market.placeOrder(&buyer,&sellerB,*opened.intent_id,"wheat",3);ASSERT_TRUE(second);
    EXPECT_EQ(runtime->intentProductDemand("bread"),0);EXPECT_EQ(runtime->intentProductDemand("wheat"),3);
    EXPECT_EQ(runtime->foodDemand(*opened.intent_id),3);
    market.updatePrice("bread");EXPECT_EQ(market.getPrice("bread"),10);
    market.updatePrice("wheat");EXPECT_GT(market.getPrice("wheat"),5);
    // An old Agent entry point still updates the same intent. Price observation
    // must refresh its projection even when this Market did not execute the fill.
    ASSERT_TRUE(runtime->ownerWork(a));
    ASSERT_TRUE(runtime->move(a,"bread",1,GoodsFlowKind::Production));
    ASSERT_TRUE(buyer.directTrade(&sellerA,"bread",1,10));
    market.updatePrice("wheat");EXPECT_EQ(market.getPrice("wheat"),5);
    EXPECT_EQ(runtime->intentProductDemand("wheat"),0);EXPECT_EQ(runtime->foodDemand(*opened.intent_id),2);
    market.cancelOrder(buyer,*second->order_id);market.updatePrice("wheat");EXPECT_EQ(market.getPrice("wheat"),5);
    EXPECT_EQ(runtime->intent(*opened.intent_id).spent,Money(10));
    EXPECT_TRUE(runtime->audit());
}

TEST_F(PurchaseIntentTest, PartiallyFilledOrderKeepsItsOwnUnspentPaymentCeiling) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(30)}},{},setup());
    const auto qb=quote(s,a,bread,10),qw=quote(s,b,wheat,5);const auto id=open(s,3,30);
    const auto r=s.execute(request(s,id,qb,2,15,true));ASSERT_EQ(r.status,SettlementStatus::PartiallySucceeded);
    EXPECT_EQ(r.amount,Money(10));EXPECT_EQ(s.order(*r.order_id).planned_quantity,Quantity(0));
    EXPECT_EQ(s.foodDemand(id),Quantity(2)); // remaining order cap5 cannot buy another bread10
    EXPECT_EQ(s.intent(id).remainingBudget(),Money(20));
    EXPECT_EQ(s.execute(request(s,id,qw,1,5)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.intent(id).spent,Money(15));EXPECT_EQ(s.foodDemand(id),Quantity(3));
}

TEST_F(PurchaseIntentTest, ForeignExpiredAndUnknownGatewayRequestsCannotChangeNeedOrBudget) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(15)}},{},setup());
    const auto q=quote(s,b,wheat,5);const auto id=open(s);
    auto foreign=request(s,id,q);foreign.actor_id=registry.actorByKey("other").id;foreign.controller_person_id=foreign.actor_id;
    EXPECT_EQ(s.execute(foreign).reason,SettlementReason::Unauthorized);
    auto expired=request(s,id,q);
    PurchaseOrderCommand future{expired.command_id,expired.request_hash,expired.expected_state_version,GameTime(2,6,next),
        home,home,q.id,q.price_version,Quantity(1),Money(5),false,id,s.intent(id).revision};
    EXPECT_EQ(s.execute(future).reason,SettlementReason::ExpiredIntent);
    const auto sequence=++next;
    PreparedOrderCommand prepared{CommandId(sequence),"run-i","invalid-quote",home,home,GameTime(1,8,sequence),
        s.stateVersion(),std::string(64,'a'),PlaceOrderAction{id,QuoteId(999),Quantity(1),Money(5),false}};
    EXPECT_EQ(CommandGateway::submitOrder(s,prepared,s.intent(id).revision,1).reason,SettlementReason::InvalidReference);
    EXPECT_EQ(s.intent(id).revision,1U);EXPECT_EQ(s.intent(id).spent,Money(0));
    EXPECT_EQ(s.intent(id).required_purchase,Quantity(3));EXPECT_EQ(s.foodDemand(id),Quantity(0));
    EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(15));
}

TEST(PurchaseProductIntentTest, BusinessWarehouseIntentUsesItsOwnBudgetAcrossGatewayAndCancellation) {
    for(const auto stock:{1,3}) {
        auto registry=ActorRegistry::fromSpecs({{"home","home",ActorKind::Person},
            {"merchant","merchant",ActorKind::Business,"home",true},
            {"producer","producer",ActorKind::Business,"home"},
            {"government","government",ActorKind::Government},{"lender","lender",ActorKind::Lender}});
        const auto owner=registry.actorByKey("home").id,merchant=registry.actorByKey("merchant").id,
            producer=registry.actorByKey("producer").id;
        ProductId product(1);GoodsSetup config;config.products={product};
        config.balances.emplace(std::make_pair(producer,product),Quantity(stock));
        SettlementService s(registry,{{registry.accountFor(owner).id,Money(1000)},
            {registry.accountFor(merchant).id,Money(20)}},{},config);
        const auto q=s.publishQuote(producer,product,Money(5),1,1,TradeChannel::Wholesale);
        const auto opened=s.execute(ProductIntentCommand{CommandId(1),std::string(64,'a'),0,GameTime(1,7,1),
            merchant,owner,Quantity(3),Money(15),Quantity(3),product});ASSERT_TRUE(opened.intent_id);
        const PreparedOrderCommand prepared{CommandId(2),"run-p","warehouse",merchant,owner,GameTime(1,7,2),s.stateVersion(),
            std::string(64,'a'),PlaceOrderAction{*opened.intent_id,q.id,Quantity(3),Money(15),true}};
        const auto filled=CommandGateway::submitOrder(s,prepared,s.intent(*opened.intent_id).revision,q.price_version);
        EXPECT_EQ(filled.filled_quantity,Quantity(stock));EXPECT_EQ(s.intent(*opened.intent_id).spent,Money(stock*5));
        EXPECT_EQ(s.balance(registry.accountFor(owner).id),Money(1000));
        EXPECT_EQ(s.balance(registry.accountFor(merchant).id),Money(20-stock*5));
        registry.closeBusiness(merchant);
        const auto cancelled=s.execute(CancelPurchaseOrderCommand{CommandId(3),std::string(64,'a'),s.stateVersion(),
            GameTime(1,7,3),merchant,owner,*filled.order_id});
        EXPECT_EQ(cancelled.status,stock==1?SettlementStatus::Succeeded:SettlementStatus::Rejected);
        if(stock==3) { EXPECT_EQ(cancelled.reason,SettlementReason::OrderClosed); }
        EXPECT_EQ(s.intent(*opened.intent_id).spent,Money(stock*5));
        EXPECT_EQ(s.goodsBalance(merchant,product),Quantity(stock));EXPECT_EQ(s.totalCash(),Money(1020));
    }
}
