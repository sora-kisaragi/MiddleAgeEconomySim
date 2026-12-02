#include "system/simulation.h"
#include <gtest/gtest.h>
#include <limits>

using namespace economy;
namespace {
class QuotedTradeTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({
        {"home","home",ActorKind::Person},{"shop","shop",ActorKind::Business,"home",true},
        {"shop2","shop2",ActorKind::Business,"home",true},
        {"producer","producer",ActorKind::Business,"home"},
        {"producer2","producer2",ActorKind::Business,"home"},
        {"government","government",ActorKind::Government},{"lender","lender",ActorKind::Lender}});
    ActorId home=registry.actorByKey("home").id,shop=registry.actorByKey("shop").id,
        shop2=registry.actorByKey("shop2").id,producer=registry.actorByKey("producer").id,
        producer2=registry.actorByKey("producer2").id;
    ProductId bread{1},wheat{2};std::uint64_t next=0;
    GoodsSetup setup(std::int64_t stock=5) {
        GoodsSetup s;s.products={bread,wheat};s.balances.emplace(std::make_pair(shop,bread),Quantity(stock));
        s.balances.emplace(std::make_pair(producer,bread),Quantity(10));return s;
    }
    Quote offer(SettlementService& s,ActorId seller,TradeChannel channel=TradeChannel::Retail,
                std::int64_t price=10,std::uint64_t day=1) {
        std::optional<StoreId> store;
        try {store=registry.storeFor(seller);}catch(const std::out_of_range&){}
        return s.publishQuote(seller,bread,Money(price),day,7,channel,store);
    }
    TradeCommand order(SettlementService& s,ActorId buyer,const Quote& quote,std::int64_t quantity=3,
                       std::int64_t cap=100,bool partial=false,std::uint64_t day=1) {
        const auto id=++next;
        const auto& actor=registry.actor(buyer);
        return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),buyer,
            actor.kind==ActorKind::Person?std::optional<ActorId>(buyer):actor.owner_person_id,
            quote.id,quote.price_version,Quantity(quantity),Money(cap),partial};
    }
};
}

TEST_F(QuotedTradeTest, CanonicalRetailExampleAtomicallyMovesCashGoodsAndTradeHistory) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)},{registry.accountFor(shop).id,Money(20)}},{},setup());
    const auto q=offer(s,shop);auto c=order(s,home,q);
    const auto r=s.execute(c);ASSERT_EQ(r.status,SettlementStatus::Succeeded);
    EXPECT_EQ(r.amount,Money(30));EXPECT_EQ(r.filled_quantity,Quantity(3));
    EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(70));EXPECT_EQ(s.balance(registry.accountFor(shop).id),Money(50));
    EXPECT_EQ(s.goodsBalance(home,bread),Quantity(3));EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(2));
    const auto trades=s.trades();ASSERT_EQ(trades.size(),1U);EXPECT_EQ(trades[0].quote_id,q.id);
    EXPECT_EQ(trades[0].quantity,Quantity(3));EXPECT_EQ(trades[0].unit_price,Money(10));EXPECT_EQ(trades[0].amount,Money(30));
    EXPECT_EQ(s.execute(c).version_after,r.version_after);EXPECT_EQ(s.trades().size(),1U);
    c.max_payment=Money(99);EXPECT_EQ(s.execute(c).reason,SettlementReason::IdConflict);
    EXPECT_EQ(s.totalCash(),Money(120));
}

TEST_F(QuotedTradeTest, TwentyCashRejectsAllOrNothingThreeButPartiallyFillsOnlyTwo) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(20)}},{},setup());
    const auto q=offer(s,shop);
    const auto all=s.execute(order(s,home,q,3,30));EXPECT_EQ(all.reason,SettlementReason::InsufficientFunds);
    EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(5));EXPECT_TRUE(s.trades().empty());
    auto c=order(s,home,q,3,30,true);const auto partial=s.execute(c);
    ASSERT_EQ(partial.status,SettlementStatus::PartiallySucceeded);EXPECT_EQ(partial.filled_quantity,Quantity(2));
    EXPECT_EQ(partial.amount,Money(20));EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(0));
    EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(3));EXPECT_EQ(s.goodsBalance(home,bread),Quantity(2));
    EXPECT_EQ(s.execute(c).status,SettlementStatus::PartiallySucceeded);EXPECT_EQ(s.trades().size(),1U);
}

TEST_F(QuotedTradeTest, PartialStockAndPaymentCeilingNeverMoveRequestedButUnfilledGoods) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)}},{},setup(1));
    const auto q=offer(s,shop);
    auto c=order(s,home,q,3,15,true);const auto result=s.execute(c);
    EXPECT_EQ(result.status,SettlementStatus::PartiallySucceeded);EXPECT_EQ(result.filled_quantity,Quantity(1));
    EXPECT_EQ(result.amount,Money(10));EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(0));
    EXPECT_EQ(s.goodsBalance(home,bread),Quantity(1));EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(90));
}

TEST_F(QuotedTradeTest, ExpiredStaleSelfAndUnknownQuotesKeepSavedRejectionReasons) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)}},{},setup());
    const auto q=offer(s,shop);
    auto expired=order(s,home,q,1,100,false,2);EXPECT_EQ(s.execute(expired).reason,SettlementReason::ExpiredQuote);
    auto stale=order(s,home,q);stale.price_version=8;EXPECT_EQ(s.execute(stale).reason,SettlementReason::StaleQuote);
    EXPECT_EQ(s.execute(order(s,shop,q,1)).reason,SettlementReason::SelfTrade);
    auto unknown=order(s,home,q);unknown.quote_id=QuoteId(999);
    EXPECT_EQ(s.execute(unknown).reason,SettlementReason::InvalidReference);
    EXPECT_EQ(s.result(expired.command_id)->reason,SettlementReason::ExpiredQuote);
    EXPECT_TRUE(s.trades().empty());EXPECT_TRUE(s.goodsHistory().empty());EXPECT_EQ(s.stateVersion(),0U);
}

TEST_F(QuotedTradeTest, StandardChannelsPermitWholesaleAndProducerInputsButNoHouseholdProducerShortcut) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)},
        {registry.accountFor(shop).id,Money(100)},{registry.accountFor(producer2).id,Money(100)}},{},setup());
    const auto wholesale=offer(s,producer,TradeChannel::Wholesale,5);
    EXPECT_EQ(s.execute(order(s,home,wholesale,1)).reason,SettlementReason::TradeFlowNotAllowed);
    EXPECT_EQ(s.execute(order(s,shop,wholesale,2)).status,SettlementStatus::Succeeded);
    const auto input=offer(s,producer,TradeChannel::ProducerInput,4);
    EXPECT_EQ(s.execute(order(s,producer2,input,2)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(order(s,shop,input,1)).reason,SettlementReason::TradeFlowNotAllowed);
    const auto replenish=offer(s,shop,TradeChannel::ProducerInput,10);
    EXPECT_EQ(s.execute(order(s,producer2,replenish,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.trades().size(),3U);EXPECT_EQ(s.totalCash(),Money(300));
}

TEST_F(QuotedTradeTest, PublishedQuoteIsImmutableAndNewDayCanHaveDifferentPrice) {
    SettlementService s(registry,{}, {},setup());
    const auto q=offer(s,shop);EXPECT_EQ(offer(s,shop).id,q.id);
    EXPECT_THROW(offer(s,shop,TradeChannel::Retail,11),std::invalid_argument);
    const auto next_day=offer(s,shop,TradeChannel::Retail,11,2);EXPECT_NE(next_day.id,q.id);
    EXPECT_EQ(s.quote(q.id).unit_price,Money(10));EXPECT_EQ(s.quote(next_day.id).unit_price,Money(11));
    EXPECT_EQ(s.stateVersion(),0U);EXPECT_EQ(s.processedCount(),0U);EXPECT_TRUE(s.trades().empty());
    EXPECT_THROW(s.publishQuote(producer,bread,Money(10),1,7,TradeChannel::Retail),std::invalid_argument);
    EXPECT_THROW(s.publishQuote(shop,bread,Money(10),1,7,TradeChannel::Retail,registry.storeFor(shop2)),std::invalid_argument);
}

TEST_F(QuotedTradeTest, DailyQuoteLookupPreservesPublicationOrderAndActivityFilter) {
    SettlementService service(registry, {}, {}, setup());
    ASSERT_LT(shop, shop2);
    const auto first = offer(service, shop2, TradeChannel::Retail, 10, 2);
    const auto yesterday = offer(service, shop, TradeChannel::Retail, 9, 1);
    const auto second = offer(service, shop, TradeChannel::Retail, 11, 2);
    const auto day = service.publicQuotes(2);
    ASSERT_EQ(day.size(), 2U);
    EXPECT_EQ(day[0].id, first.id);
    EXPECT_EQ(day[1].id, second.id);
    EXPECT_EQ(service.publicQuotes(1).at(0).id, yesterday.id);
    registry.closeBusiness(shop2);
    const auto active = service.publicQuotes(2);
    ASSERT_EQ(active.size(), 1U);
    EXPECT_EQ(active[0].id, second.id);
    EXPECT_TRUE(service.publicQuotes(0).empty());
}

TEST_F(QuotedTradeTest, QuantityAndAmountOverflowNeverPublishOneSide) {
    auto goods=setup();goods.balances.emplace(std::make_pair(home,bread),Quantity(std::numeric_limits<std::int64_t>::max()));
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)}},{},goods);
    const auto q=offer(s,shop);
    EXPECT_EQ(s.execute(order(s,home,q,1)).reason,SettlementReason::AmountOverflow);
    const auto huge=offer(s,shop2,TradeChannel::Retail,std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ(s.execute(order(s,home,huge,2,100,true)).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(5));EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(100));
    EXPECT_TRUE(s.trades().empty());EXPECT_TRUE(s.goodsHistory().empty());
}

TEST_F(QuotedTradeTest, ClosedSellerCannotHonorPreviouslyPublishedQuoteAndOldPaidGoodsCannotBypassQuotes) {
    SettlementService s(registry,{{registry.accountFor(home).id,Money(100)}},{},setup());
    const auto q=offer(s,shop);
    CashTransferCommand old{CommandId(++next),std::string(64,'a'),0,GameTime(1,6,next),home,home,
        registry.accountFor(home).id,{{registry.accountFor(shop).id,Money(1)}},PaidGoods{shop,bread,Quantity(1)}};
    EXPECT_EQ(s.execute(old).reason,SettlementReason::Unauthorized);
    registry.closeBusiness(shop);
    EXPECT_EQ(s.execute(order(s,home,q,1)).reason,SettlementReason::InactiveActor);
    EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(100));EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(5));
}

TEST_F(QuotedTradeTest, EveryFaultBoundaryPreservesTradeHistoryCashInventoryResultAndEventId) {
    for(auto stage:{SettlementStage::AfterInput,SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool fail=true;
        SettlementService s(registry,{{registry.accountFor(home).id,Money(100)}},
            [&](SettlementStage point){if(fail&&stage==point)throw std::bad_alloc();},setup());
        const auto q=offer(s,shop);auto c=order(s,home,q,3);
        EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_TRUE(s.trades().empty());EXPECT_TRUE(s.goodsHistory().empty());EXPECT_EQ(s.processedCount(),0U);
        EXPECT_EQ(s.goodsBalance(shop,bread),Quantity(5));EXPECT_EQ(s.balance(registry.accountFor(home).id),Money(100));
        fail=false;ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
        EXPECT_EQ(s.trades()[0].id,EventId(1));EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
        EXPECT_EQ(s.trades().size(),1U);
    }
}

TEST_F(QuotedTradeTest, MarketAndLegacyDirectTradeUsePublishedStorePriceRatherThanReferenceOrCallerPrice) {
    auto config=setup();config.balances.emplace(std::make_pair(shop2,bread),Quantity(5));
    auto runtime=std::make_shared<RuntimeGoods>(registry,config,std::map<std::string,ProductId>{{"bread",bread},{"wheat",wheat}},
        std::map<AccountId,Money>{{registry.accountFor(home).id,Money(100)},{registry.accountFor(shop).id,Money(20)}});
    runtime->beginDay();Person buyer;buyer.id=home;buyer.runtime_goods=runtime;
    Business seller;seller.id=shop;seller.product="bread";seller.price=100;seller.runtime_goods=runtime;
    Market market;market.bindGoods(runtime);market.registerProduct("bread",100);market.listOwner(seller);
    EXPECT_FALSE(buyer.directTrade(&seller,"bread",2,10)); // no published quote yet
    market.publishQuote(seller,"bread",10,TradeChannel::Retail,7);
    EXPECT_FALSE(buyer.directTrade(&seller,"bread",2,1)); // caller cannot set seller price
    EXPECT_TRUE(buyer.directTrade(&seller,"bread",2,11));
    EXPECT_EQ(buyer.cash(),80);EXPECT_EQ(seller.cash(),40);
    EXPECT_TRUE(market.transact(&buyer,&seller,"bread",1));EXPECT_EQ(buyer.cash(),70);
    EXPECT_EQ(runtime->trades().back().unit_price,Money(10));EXPECT_EQ(market.getPrice("bread"),100);
    Business second;second.id=shop2;second.product="bread";second.runtime_goods=runtime;
    market.publishQuote(second,"bread",12,TradeChannel::Retail,7);
    ASSERT_TRUE(market.transact(&buyer,&second,"bread",1));
    EXPECT_EQ(buyer.cash(),58);EXPECT_EQ(second.cash(),12);
    EXPECT_EQ(runtime->trades().back().unit_price,Money(12));
    EXPECT_TRUE(runtime->audit());
}

TEST_F(QuotedTradeTest, RealMarketBusinessPurchaseEntersSameWholesaleSettlement) {
    auto runtime=std::make_shared<RuntimeGoods>(registry,setup(),std::map<std::string,ProductId>{{"bread",bread},{"wheat",wheat}},
        std::map<AccountId,Money>{{registry.accountFor(shop).id,Money(20)}});
    runtime->beginDay();Business merchant,source;
    merchant.id=shop;merchant.product="bread";merchant.runtime_goods=runtime;
    source.id=producer;source.product="bread";source.runtime_goods=runtime;
    Market market;market.bindGoods(runtime);market.registerProduct("bread",100);
    market.publishQuote(source,"bread",5,TradeChannel::Wholesale,3);
    const auto result=market.transactOrder(&merchant,&source,"bread",3,20,false);
    ASSERT_TRUE(result);EXPECT_EQ(result->status,SettlementStatus::Succeeded);
    EXPECT_EQ(merchant.cash(),5);EXPECT_EQ(source.cash(),15);
    EXPECT_EQ(runtime->balance(shop,"bread"),8);EXPECT_EQ(runtime->balance(producer,"bread"),7);
    EXPECT_EQ(runtime->trades().size(),1U);EXPECT_TRUE(runtime->audit());
}

TEST_F(QuotedTradeTest, ExistingMaterialPurchaseProcessingWholesaleAndRetailShareOneLedger) {
    auto config=setup(0);config.balances.emplace(std::make_pair(producer,wheat),Quantity(8));
    config.labor.emplace(producer2,Quantity(2));
    config.worker_capacity.emplace(home,Quantity(2));
    config.recipes.emplace("bread",ProcessingRecipe{{{wheat,Quantity(2)}},{{bread,Quantity(3)}},Quantity(1)});
    auto runtime=std::make_shared<RuntimeGoods>(registry,config,std::map<std::string,ProductId>{{"bread",bread},{"wheat",wheat}},
        std::map<AccountId,Money>{{registry.accountFor(home).id,Money(100)},
            {registry.accountFor(shop).id,Money(20)},{registry.accountFor(producer2).id,Money(20)}});
    runtime->beginDay();
    Business source,mill,merchant;Person consumer;
    source.id=producer;source.product="wheat";source.runtime_goods=runtime;
    mill.id=producer2;mill.product="bread";mill.runtime_goods=runtime;
    merchant.id=shop;merchant.product="bread";merchant.runtime_goods=runtime;
    consumer.id=home;consumer.runtime_goods=runtime;
    Market market;market.bindGoods(runtime);market.registerProduct("wheat",50);market.registerProduct("bread",50);
    market.publishQuote(source,"wheat",2,TradeChannel::ProducerInput,1);
    auto material=market.transactOrder(&mill,&source,"wheat",2,4);
    ASSERT_TRUE(material);ASSERT_EQ(material->status,SettlementStatus::Succeeded);
    ASSERT_TRUE(runtime->process(producer2,"bread",1));
    market.publishQuote(mill,"bread",5,TradeChannel::Wholesale,1);
    auto wholesale=market.transactOrder(&merchant,&mill,"bread",2,10);
    ASSERT_TRUE(wholesale);ASSERT_EQ(wholesale->status,SettlementStatus::Succeeded);
    market.publishQuote(merchant,"bread",10,TradeChannel::Retail,1);
    ASSERT_TRUE(market.transact(&consumer,&merchant,"bread",1));
    EXPECT_EQ(consumer.cash(),90);EXPECT_EQ(merchant.cash(),20);EXPECT_EQ(mill.cash(),26);EXPECT_EQ(source.cash(),4);
    EXPECT_EQ(runtime->balance(producer,"wheat"),6);EXPECT_EQ(runtime->balance(producer2,"wheat"),0);
    EXPECT_EQ(runtime->balance(producer2,"bread"),1);EXPECT_EQ(runtime->balance(shop,"bread"),1);
    EXPECT_EQ(runtime->balance(home,"bread"),1);EXPECT_EQ(runtime->trades().size(),3U);
    EXPECT_EQ(runtime->totalCash(),140);EXPECT_TRUE(runtime->audit());
}
