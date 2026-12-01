#include "core/settlement_service.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
using namespace economy;
namespace {
class AccountingLedgerTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({{"p","p",ActorKind::Person},{"h","h",ActorKind::Person},
        {"farm","farm",ActorKind::Business,"p"},{"mill","mill",ActorKind::Business,"p"},
        {"shop","shop",ActorKind::Business,"p",true},{"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}});
    ActorId p=registry.actorByKey("p").id,h=registry.actorByKey("h").id,farm=registry.actorByKey("farm").id,
        mill=registry.actorByKey("mill").id,shop=registry.actorByKey("shop").id,g=registry.actorByKey("g").id,l=registry.actorByKey("l").id;
    ProductId raw{1},bread{2},tool{3};std::uint64_t seq=0,day=1;
    AccountId account(ActorId a){return registry.accountFor(a).id;}
    GoodsSetup goods() {GoodsSetup s;s.products={raw,bread,tool};s.tool_products.emplace(tool,ToolDefinition{Quantity(3)});return s;}
    GoodsSetup stock(ActorId actor,ProductId product,std::int64_t quantity,std::int64_t cost) {
        auto s=goods();s.balances.emplace(std::make_pair(actor,product),Quantity(quantity));s.book_values.emplace(std::make_pair(actor,product),Money(cost));return s;
    }
    TradeCommand trade(SettlementService& s,ActorId seller,ActorId buyer,ProductId product,std::int64_t quantity,std::int64_t price) {
        auto channel=registry.actor(buyer).kind==ActorKind::Person?TradeChannel::Retail:TradeChannel::ProducerInput;
        std::optional<StoreId> store;
        try {store=registry.storeFor(seller);}catch(const std::out_of_range&) {}
        const auto quote=s.publishQuote(seller,product,Money(price),day,1,channel,store);
        auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),buyer,
            registry.actor(buyer).kind==ActorKind::Person?std::optional<ActorId>(buyer):std::optional<ActorId>(p),
            quote.id,quote.price_version,Quantity(quantity),Money(price).multiply(quantity),false};
    }
    void start(SettlementService& s,std::int64_t capacity=10) {
        auto id=++seq;ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::Advance,{}}).status,SettlementStatus::Succeeded);
        id=++seq;ASSERT_EQ(s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},LaborDayAction::SetCapacity,{{p,Quantity(capacity)}}}).status,SettlementStatus::Succeeded);
    }
    EmploymentCommand hire(SettlementService& s,std::int64_t amount,std::int64_t units=1) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,3,id),mill,p,p,Quantity(units),Money(amount)};}
    GoodsProcessingCommand process(SettlementService& s,std::string recipe="make") {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),mill,p,recipe,Quantity(1)};}
    ToolCommand toolCommand(SettlementService& s,ActorId owner,ToolAction action,std::int64_t wear=0) {auto id=++seq;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),owner,p,ToolId(1),action,Quantity(wear)};}
};
}
TEST(AccountingMathTest, ProportionalIssuesDrainAllCostAndHandleMaximumIntegers) {
    Money cost(10);Quantity quantity(3);std::int64_t sum=0;
    for(int i=0;i<3;++i){auto issued=proportionalCost(cost,Quantity(1),quantity);sum+=issued.value();cost=cost.subtract(issued);quantity=quantity.subtract(Quantity(1));}
    EXPECT_EQ(sum,10);EXPECT_EQ(cost,Money(0));
    const auto max=std::numeric_limits<std::int64_t>::max();
    EXPECT_EQ(proportionalCost(Money(max),Quantity(max-1),Quantity(max)),Money(max-1));
    EXPECT_THROW(proportionalCost(Money(1),Quantity(1),Quantity(0)),std::invalid_argument);
    EXPECT_EQ(exactSignedSum({max,max,-max}),max);EXPECT_EQ(exactSignedSum({-max,-max,max}),-max);
    EXPECT_EQ(exactSignedSum({std::numeric_limits<std::int64_t>::min(),max,1}),0);
    EXPECT_THROW(exactSignedSum({max,1}),std::overflow_error);
}
TEST_F(AccountingLedgerTest, PurchasesUsePriceSellerCostBecomesCostOfSalesAndCashDiffersFromProfit) {
    auto setup=stock(farm,raw,3,10);setup.balances.emplace(std::make_pair(mill,raw),Quantity(1));setup.book_values.emplace(std::make_pair(mill,raw),Money(2));
    SettlementService s(registry,{{account(mill),Money(100)}},{},setup);
    auto command=trade(s,farm,mill,raw,2,5);ASSERT_EQ(s.execute(command).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(command).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(farm,raw),Money(4));EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(12));
    EXPECT_EQ(s.accounting(farm).sales,Money(10));EXPECT_EQ(s.accounting(farm).cost_of_sales,Money(6));EXPECT_EQ(s.accounting(farm).profit,4);
    EXPECT_EQ(s.accounting(mill).profit,0);EXPECT_EQ(s.accounting(mill).operating_cash_flow,-10);EXPECT_EQ(s.netCashFlow(mill),-10);
    EXPECT_EQ(s.accounting(mill).opening_capital,Money(102));EXPECT_EQ(s.costHistory().size(),2U);EXPECT_EQ(s.totalCash(),Money(100));
}
TEST_F(AccountingLedgerTest, SplitSalesAndFinalSaleLeaveNoRoundingCost) {
    SettlementService s(registry,{{account(h),Money(100)}},{},stock(shop,raw,3,10));
    for(int i=0;i<3;++i)ASSERT_EQ(s.execute(trade(s,shop,h,raw,1,7)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(shop,raw),Money(0));EXPECT_EQ(s.inventoryBookValue(h,raw),Money(21));
    EXPECT_EQ(s.accounting(shop).cost_of_sales,Money(10));EXPECT_EQ(s.accounting(shop).profit,11);EXPECT_EQ(s.accounting(shop).sales,Money(21));
    EXPECT_EQ(s.costHistory()[0].cost,Money(3));EXPECT_EQ(s.costHistory()[2].cost,Money(3));EXPECT_EQ(s.costHistory()[4].cost,Money(4));
}
TEST_F(AccountingLedgerTest, ProcessingTransfersOnlyMaterialsAndNeverCapitalizesPrepaidWagesOrWear) {
    auto setup=stock(mill,raw,3,10);setup.recipes.emplace("make",ProcessingRecipe{{{raw,Quantity(2)}},{{bread,Quantity(1)}},Quantity(1)});
    setup.tools.push_back({ToolId(1),mill,tool,Quantity(3),Quantity(3),Money(10)});
    SettlementService s(registry,{{account(mill),Money(100)}},{},setup);start(s);
    ASSERT_EQ(s.execute(hire(s,5,2)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(process(s)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Equip)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(4));EXPECT_EQ(s.inventoryBookValue(mill,bread),Money(6));
    EXPECT_EQ(s.accounting(mill).wages,Money(5));EXPECT_EQ(s.accounting(mill).wear,Money(3));EXPECT_EQ(s.accounting(mill).profit,-8);
    EXPECT_EQ(s.accounting(mill).operating_cash_flow,-5);EXPECT_EQ(s.netCashFlow(mill),-5);EXPECT_EQ(s.totalCash(),Money(100));
}
TEST_F(AccountingLedgerTest, ToolWearUsesCumulativeDifferenceAndLastBreakDropsEntireValueOnce) {
    auto setup=goods();setup.tools.push_back({ToolId(1),mill,tool,Quantity(3),Quantity(3),Money(10)});
    SettlementService s(registry,{}, {},setup);
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Equip)).status,SettlementStatus::Succeeded);
    for(auto expected:{3,6,10}) {ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).status,SettlementStatus::Succeeded);EXPECT_EQ(s.accounting(mill).wear,Money(expected));}
    EXPECT_EQ(s.toolBookValue(mill,tool),Money(0));EXPECT_EQ(s.accounting(mill).profit,-10);EXPECT_EQ(s.totalCash(),Money(0));
    EXPECT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).reason,SettlementReason::ToolUnavailable);EXPECT_EQ(s.accounting(mill).wear,Money(10));
}
TEST_F(AccountingLedgerTest, ToolPurchaseRevaluesAcquisitionCostAndNewWearBasis) {
    auto setup=goods();setup.tools.push_back({ToolId(1),shop,tool,Quantity(3),Quantity(3),Money(10)});
    SettlementService s(registry,{{account(mill),Money(100)}},{},setup);
    ASSERT_EQ(s.execute(trade(s,shop,mill,tool,1,7)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(shop).cost_of_sales,Money(10));EXPECT_EQ(s.accounting(shop).profit,-3);EXPECT_EQ(s.toolBookValue(mill,tool),Money(7));
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Equip)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).wear,Money(2));EXPECT_EQ(s.toolBookValue(mill,tool),Money(5));EXPECT_EQ(s.accounting(mill).profit,-2);
}
TEST_F(AccountingLedgerTest, OpeningUsedToolRequiresAndContinuesHistoricalWearBasis) {
    auto setup=goods();setup.tools.push_back({ToolId(1),mill,tool,Quantity(3),Quantity(2),Money(7),ToolState::Equipped});
    EXPECT_THROW((SettlementService(registry,{}, {},setup)),std::invalid_argument);
    setup.tool_wear_bases.emplace(ToolId(1),ToolWearBasis{Money(10),Money(3)});
    SettlementService s(registry,{}, {},setup);
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).wear,Money(3));EXPECT_EQ(s.toolBookValue(mill,tool),Money(4));
    ASSERT_EQ(s.execute(toolCommand(s,mill,ToolAction::Wear,1)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).wear,Money(7));EXPECT_EQ(s.toolBookValue(mill,tool),Money(0));
}
TEST_F(AccountingLedgerTest, ProcessingToolOutputsAllocateExactlyMaterialCostAcrossIds) {
    auto setup=stock(mill,raw,1,10);setup.labor.emplace(mill,Quantity(1));setup.worker_capacity.emplace(p,Quantity(1));
    setup.recipes.emplace("make",ProcessingRecipe{{{raw,Quantity(1)}},{{tool,Quantity(3)}},Quantity(1)});
    SettlementService s(registry,{}, {},setup);
    ASSERT_EQ(s.execute(process(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(0));EXPECT_EQ(s.toolBookValue(mill,tool),Money(10));
    EXPECT_EQ(s.tool(ToolId(1)).book_value,Money(4));EXPECT_EQ(s.tool(ToolId(2)).book_value,Money(3));EXPECT_EQ(s.tool(ToolId(3)).book_value,Money(3));
    EXPECT_EQ(s.accounting(mill).profit,0);
}
TEST_F(AccountingLedgerTest, CapitalLoanAndPrincipalRepaymentDoNotBecomeProfitOrOperatingCash) {
    SettlementService s(registry,{{account(l),Money(1000)},{account(mill),Money(1000)}});
    auto id=++seq;ASSERT_EQ(s.execute(LoanOriginationCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),l,{},mill,Money(100),500}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).profit,0);EXPECT_EQ(s.accounting(mill).operating_cash_flow,0);EXPECT_EQ(s.netCashFlow(mill),100);
    id=++seq;ASSERT_EQ(s.execute(LoanRepaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(31,10,id),mill,p}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).profit,-5);EXPECT_EQ(s.accounting(mill).operating_cash_flow,-5);EXPECT_EQ(s.netCashFlow(mill),-5);
    EXPECT_EQ(s.accounting(l).profit,5);EXPECT_EQ(s.accounting(l).operating_cash_flow,5);EXPECT_EQ(s.totalCash(),Money(2000));
}
TEST_F(AccountingLedgerTest, CombinedMaximumLoanWriteoffKeepsPrincipalAndInterestSeparateAndOutOfBorrowerProfit) {
    const Money max(std::numeric_limits<std::int64_t>::max());SettlementService s(registry,{{account(l),max}});
    auto id=++seq;ASSERT_EQ(s.execute(LoanOriginationCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),l,{},mill,max,10000,0}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),mill,p,account(mill),{{account(p),max}}}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(LoanRepaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(31,10,id),mill,p}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).forgiven_principal,max);EXPECT_EQ(s.accounting(mill).forgiven_interest,max);
    EXPECT_EQ(s.accounting(mill).profit,-max.value());EXPECT_EQ(s.accounting(l).profit,-max.value());
    EXPECT_EQ(s.accounting(l).bad_debt_principal,max);EXPECT_EQ(s.accounting(l).bad_debt_interest,max);EXPECT_EQ(s.totalCash(),max);
}
TEST_F(AccountingLedgerTest, DistributionChangesUndistributedProfitAndFinancingCashButNotProfit) {
    SettlementService s(registry,{{account(h),Money(100)}},{},stock(shop,raw,3,10));
    ASSERT_EQ(s.execute(trade(s,shop,h,raw,3,7)).status,SettlementStatus::Succeeded);
    const auto id=++seq;ASSERT_EQ(s.execute(IncomePaymentCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,11,id),shop,p,p,Money(2)}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(shop).profit,11);EXPECT_EQ(s.accounting(shop).undistributedProfit(),9);
    EXPECT_EQ(s.accounting(shop).operating_cash_flow,21);EXPECT_EQ(s.netCashFlow(shop),19);
}
TEST_F(AccountingLedgerTest, FreeTransferCarriesCostAndDisposalRecognizesRemainingCostAsLoss) {
    SettlementService s(registry,{}, {},stock(mill,raw,3,10));
    auto id=++seq;ASSERT_EQ(s.execute(GoodsFlowCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),mill,p,GoodsFlowKind::Transfer,raw,Quantity(2),farm}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(4));EXPECT_EQ(s.inventoryBookValue(farm,raw),Money(6));
    id=++seq;ASSERT_EQ(s.execute(GoodsFlowCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),mill,p,GoodsFlowKind::Disposal,raw,Quantity(1),{}}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(0));EXPECT_EQ(s.accounting(mill).inventory_loss,Money(4));EXPECT_EQ(s.accounting(mill).profit,-4);
}
TEST_F(AccountingLedgerTest, CostOverflowRejectsWholeTradeAndOpeningCostRequiresOwnedStock) {
    auto setup=stock(mill,raw,1,std::numeric_limits<std::int64_t>::max());setup.balances.emplace(std::make_pair(farm,raw),Quantity(1));
    SettlementService s(registry,{{account(farm),Money(10)}},{},setup);
    // Fund buyer after Day0 so opening capital remains representable.
    auto id=++seq;ASSERT_EQ(s.execute(CashTransferCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(1,6,id),farm,p,account(farm),{{account(mill),Money(1)}}}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(trade(s,farm,mill,raw,1,1)).reason,SettlementReason::AmountOverflow);
    EXPECT_EQ(s.goodsBalance(mill,raw),Quantity(1));EXPECT_EQ(s.balance(account(mill)),Money(1));EXPECT_EQ(s.accounting(farm).sales,Money(0));
    setup=goods();setup.book_values.emplace(std::make_pair(mill,raw),Money(1));EXPECT_THROW((SettlementService(registry,{}, {},setup)),std::invalid_argument);
}
TEST_F(AccountingLedgerTest, AccountingFailureDoesNotPublishTradeAssetsCostsProfitOrResultAndRetryWorks) {
    bool fail=true;SettlementService s(registry,{{account(h),Money(100)}},[&](SettlementStage stage){if(fail&&stage==SettlementStage::AfterAccounting)throw std::bad_alloc();},stock(shop,raw,3,10));
    auto command=trade(s,shop,h,raw,1,7);EXPECT_THROW(s.execute(command),std::bad_alloc);
    EXPECT_EQ(s.inventoryBookValue(shop,raw),Money(10));EXPECT_EQ(s.goodsBalance(shop,raw),Quantity(3));EXPECT_EQ(s.balance(account(h)),Money(100));
    EXPECT_EQ(s.accounting(shop).profit,0);EXPECT_TRUE(s.accountingHistory().empty());EXPECT_TRUE(s.costHistory().empty());EXPECT_EQ(s.processedCount(),0U);
    fail=false;EXPECT_EQ(s.execute(command).status,SettlementStatus::Succeeded);
}
TEST(AccountingDailyTest, ActualDailyEntryReportsRevenueWageProfitAndCashSeparately) {
    std::vector<Person> people(1);people[0].money=100;people[0].daily_income=10;
    std::vector<Business> businesses(1);businesses[0].money=100;businesses[0].product="小麦";businesses[0].price=5;businesses[0].daily_production=2;
    Government g;LoanProvider l;Market market;std::vector<TradeRoute> routes;
    ASSERT_TRUE(runOwnedDay(people,businesses,market,g,l,routes));auto runtime=people[0].runtime_goods;
    auto totals=runtime->accounting(*businesses[0].id);
    EXPECT_EQ(totals.sales,Money(5));EXPECT_EQ(totals.wages,Money(10));EXPECT_EQ(totals.profit,-5);EXPECT_EQ(totals.operating_cash_flow,-5);
    EXPECT_EQ(runtime->inventoryBookValue(*businesses[0].id,"小麦"),Money(0));EXPECT_EQ(runtime->netCashFlow(*businesses[0].id),-5);EXPECT_EQ(runtime->totalCash(),200);
}
TEST_F(AccountingLedgerTest, MultiProductOutputSharesAllMaterialsAndLeavesNoCostOnConsumedInput) {
    auto setup=stock(mill,raw,1,10);setup.labor.emplace(mill,Quantity(1));setup.worker_capacity.emplace(p,Quantity(1));
    setup.recipes.emplace("make",ProcessingRecipe{{{raw,Quantity(1)}},{{bread,Quantity(2)},{tool,Quantity(1)}},Quantity(1)});
    SettlementService s(registry,{}, {},setup);
    ASSERT_EQ(s.execute(process(s)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(0));EXPECT_EQ(s.inventoryBookValue(mill,bread),Money(6));
    EXPECT_EQ(s.inventoryBookValue(mill,tool),Money(4));EXPECT_EQ(s.accounting(mill).profit,0);
}
TEST_F(AccountingLedgerTest, BudgetedSubsidyIsIncomeButPublicWagesAreNotCountedTwice) {
    SettlementService s(registry,{{account(g),Money(100)}});start(s);
    auto id=++seq;ASSERT_EQ(s.execute(GovernmentBudgetCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,1,id),g,{},Money(100),
        {{p,SpendingKind::PublicWage,Money(10),0},{mill,SpendingKind::BusinessSubsidy,Money(7),0}}}).status,SettlementStatus::Succeeded);
    id=++seq;ASSERT_EQ(s.execute(GovernmentSpendCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,2,id),g,{}}).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.accounting(mill).subsidies,Money(7));EXPECT_EQ(s.accounting(mill).profit,7);EXPECT_EQ(s.accounting(mill).operating_cash_flow,7);
    EXPECT_EQ(s.accounting(g).wages,Money(10));EXPECT_EQ(s.accounting(g).operating_cash_flow,-17);EXPECT_EQ(s.accounting(p).operating_cash_flow,10);
    EXPECT_EQ(s.totalCash(),Money(100));
}
TEST_F(AccountingLedgerTest, ProcessingAndWearAccountingFailureKeepMaterialsBookValuesAndExpenses) {
    for(bool wear:{false,true}) {
        auto setup=stock(mill,raw,3,10);setup.labor.emplace(mill,Quantity(1));setup.worker_capacity.emplace(p,Quantity(1));
        setup.recipes.emplace("make",ProcessingRecipe{{{raw,Quantity(2)}},{{bread,Quantity(1)}},Quantity(1)});
        setup.tools.push_back({ToolId(1),mill,tool,Quantity(3),Quantity(3),Money(10),ToolState::Equipped});
        seq=0;bool fail=true;
        SettlementService s(registry,{},[&](SettlementStage stage){if(fail&&stage==SettlementStage::AfterAccounting)throw std::bad_alloc();},setup);
        if(wear) {auto c=toolCommand(s,mill,ToolAction::Wear,1);EXPECT_THROW(s.execute(c),std::bad_alloc);fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);}
        else {auto c=process(s);EXPECT_THROW(s.execute(c),std::bad_alloc);EXPECT_EQ(s.inventoryBookValue(mill,raw),Money(10));EXPECT_EQ(s.inventoryBookValue(mill,bread),Money(0));fail=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);}
        EXPECT_EQ(s.accounting(mill).wear,Money(wear?3:0));EXPECT_EQ(s.totalCash(),Money(0));
    }
}
