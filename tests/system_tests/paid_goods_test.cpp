#include "core/settlement_service.h"
#include <gtest/gtest.h>
using namespace economy;

TEST(PaidGoodsTest, FaultsNeverPublishCashGoodsOrResultAndReplayDoesNotDuplicate) {
    auto registry=ActorRegistry::fromSpecs({{"p","p",ActorKind::Person},
        {"b","b",ActorKind::Business,"p",true},{"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}});
    const auto p=registry.actorByKey("p").id, b=registry.actorByKey("b").id;
    const auto pa=registry.accountFor(p).id, ba=registry.accountFor(b).id;
    const ProductId product(1);
    GoodsSetup setup; setup.products={product}; setup.balances.emplace(std::make_pair(b,product),Quantity(5));
    for(auto stage:{SettlementStage::AfterInput,SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool fault=true;
        SettlementService service(registry,{{pa,Money(400)}},[&](SettlementStage current){
            if(fault && current==stage) throw std::bad_alloc();
        },setup);
        const auto quote=service.publishQuote(b,product,Money(5),1,1,TradeChannel::Retail,registry.storeFor(b));
        TradeCommand command{CommandId(1),std::string(64,'a'),0,GameTime(1,6,1),p,p,
            quote.id,quote.price_version,Quantity(2),Money(10),false};
        EXPECT_THROW(service.execute(command),std::bad_alloc);
        EXPECT_EQ(service.balance(pa).value(),400); EXPECT_EQ(service.balance(ba).value(),0);
        EXPECT_EQ(service.goodsBalance(b,product).value(),5); EXPECT_EQ(service.goodsBalance(p,product).value(),0);
        EXPECT_TRUE(service.goodsHistory().empty()); EXPECT_EQ(service.processedCount(),0U);
        fault=false;
        ASSERT_EQ(service.execute(command).status,SettlementStatus::Succeeded);
        EXPECT_EQ(service.balance(pa).value(),390); EXPECT_EQ(service.balance(ba).value(),10);
        EXPECT_EQ(service.totalCash().value(),400);
        ASSERT_EQ(service.execute(command).status,SettlementStatus::Succeeded);
        EXPECT_EQ(service.goodsHistory().size(),2U); EXPECT_EQ(service.processedCount(),1U);
        command.quantity=Quantity(3);
        EXPECT_EQ(service.execute(command).reason,SettlementReason::IdConflict);
        EXPECT_EQ(service.goodsBalance(b,product).value(),3);
    }
}

TEST(PaidGoodsTest, RecipientQuantityOverflowKeepsBothCashAndGoodsUnchanged) {
    auto registry=ActorRegistry::fromSpecs({{"p","p",ActorKind::Person},
        {"b","b",ActorKind::Business,"p",true},{"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}});
    const auto p=registry.actorByKey("p").id, b=registry.actorByKey("b").id;
    const ProductId product(1); GoodsSetup setup; setup.products={product};
    setup.balances.emplace(std::make_pair(p,product),Quantity(std::numeric_limits<std::int64_t>::max()));
    setup.balances.emplace(std::make_pair(b,product),Quantity(5));
    SettlementService service(registry,{{registry.accountFor(p).id,Money(100)}},{},setup);
    const auto quote=service.publishQuote(b,product,Money(10),1,1,TradeChannel::Retail,registry.storeFor(b));
    TradeCommand command{CommandId(1),std::string(64,'a'),0,GameTime(1,6,1),p,p,
        quote.id,quote.price_version,Quantity(1),Money(10),false};
    EXPECT_EQ(service.execute(command).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(service.totalCash().value(),100); EXPECT_EQ(service.balance(registry.accountFor(p).id).value(),100);
    EXPECT_EQ(service.goodsBalance(b,product).value(),5); EXPECT_TRUE(service.goodsHistory().empty());
}
