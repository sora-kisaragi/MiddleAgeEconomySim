#include "core/settlement_service.h"
#include "../owned_day_fixture.h"
#include <gtest/gtest.h>
using namespace economy;
namespace {
class LaborLedgerTest : public ::testing::Test {
protected:
    ActorRegistry registry=ActorRegistry::fromSpecs({{"owner","owner",ActorKind::Person},
        {"worker","worker",ActorKind::Person},{"a","a",ActorKind::Business,"owner"},
        {"b","b",ActorKind::Business,"owner"},{"gov","gov",ActorKind::Government},
        {"lender","lender",ActorKind::Lender}});
    ActorId owner=registry.actorByKey("owner").id,worker=registry.actorByKey("worker").id,
        a=registry.actorByKey("a").id,b=registry.actorByKey("b").id,gov=registry.actorByKey("gov").id;
    ProductId raw{1},out{2};
    std::uint64_t id=0,day=1;
    GoodsSetup goods() {
        GoodsSetup value;value.products={raw,out};
        value.recipes.emplace("make",ProcessingRecipe{{{raw,Quantity(2)}},{{out,Quantity(1)}},Quantity(1)});
        return value;
    }
    std::map<AccountId,Money> cash() {return {{registry.accountFor(a).id,Money(100)},{registry.accountFor(b).id,Money(100)}};}
    SettlementResult laborDay(SettlementService& s,LaborDayAction action,std::map<ActorId,Quantity> cap={},unsigned phase=1) {
        ++id;return s.execute(LaborDayCommand{CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,phase,id),gov,{},action,cap});
    }
    void start(SettlementService& s,std::int64_t cap=2) {
        ASSERT_EQ(laborDay(s,LaborDayAction::Advance).status,SettlementStatus::Succeeded);
        ASSERT_EQ(laborDay(s,LaborDayAction::SetCapacity,{{worker,Quantity(cap)},{owner,Quantity(cap)}}).status,SettlementStatus::Succeeded);
    }
    EmploymentCommand hire(SettlementService& s,ActorId employer,ActorId person,std::int64_t units=1,std::int64_t wage=10) {
        ++id;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,3,id),employer,owner,person,Quantity(units),Money(wage)};
    }
    GoodsProcessingCommand process(SettlementService& s) {
        ++id;return {CommandId(id),std::string(64,'a'),s.stateVersion(),GameTime(day,6,id),a,owner,"make",Quantity(1)};
    }
};
}
TEST_F(LaborLedgerTest, PrepaidWageAndSlotsCommitOnceAndReplayDoesNotPayAgain) {
    SettlementService s(registry,cash(),{},goods());start(s);
    auto c=hire(s,a,worker,2,30);ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.balance(registry.accountFor(a).id),Money(70));EXPECT_EQ(s.balance(registry.accountFor(worker).id),Money(30));
    EXPECT_EQ(s.availableLabor(a),Quantity(2));EXPECT_EQ(s.remainingCapacity(worker),Quantity(0));
    EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);EXPECT_EQ(s.laborHistory().size(),1U);
    auto changed=c;changed.wage=Money(31);EXPECT_EQ(s.execute(changed).reason,SettlementReason::IdConflict);
    EXPECT_EQ(s.totalCash(),Money(200));
}
TEST_F(LaborLedgerTest, InsufficientFundsNeitherPaysNorAllocatesOrCreatesUnpaidWages) {
    SettlementService s(registry,cash(),{},goods());start(s);
    auto c=hire(s,a,worker,2,101);const auto version=s.stateVersion();
    EXPECT_EQ(s.execute(c).reason,SettlementReason::InsufficientFunds);
    EXPECT_EQ(s.stateVersion(),version);EXPECT_TRUE(s.laborSlots().empty());EXPECT_TRUE(s.laborHistory().empty());
    EXPECT_EQ(s.balance(registry.accountFor(a).id),Money(100));EXPECT_EQ(s.balance(registry.accountFor(worker).id),Money(0));
    EXPECT_EQ(s.remainingCapacity(worker),Quantity(2));
}
TEST_F(LaborLedgerTest, MultipleEmployersAndOwnerWorkShareOnePersonalCapacity) {
    SettlementService s(registry,cash(),{},goods());start(s,1);
    ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(hire(s,b,worker)).reason,SettlementReason::LaborCapacityExceeded);
    ASSERT_EQ(s.execute(hire(s,a,owner,1,0)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(hire(s,b,owner,1,0)).reason,SettlementReason::LaborCapacityExceeded);
    EXPECT_EQ(s.execute(hire(s,b,worker,1,0)).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(s.availableLabor(a),Quantity(2));EXPECT_EQ(s.availableLabor(b),Quantity(0));
}
TEST_F(LaborLedgerTest, MissingInputsLeavePrepaidWageAndUnconsumedSlotsIntact) {
    SettlementService s(registry,cash(),{},goods());start(s);
    ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(process(s)).reason,SettlementReason::InsufficientGoods);
    EXPECT_EQ(s.availableLabor(a),Quantity(1));EXPECT_EQ(s.balance(registry.accountFor(worker).id),Money(10));
    EXPECT_EQ(s.balance(registry.accountFor(a).id),Money(90));EXPECT_EQ(s.laborHistory().size(),1U);
}
TEST_F(LaborLedgerTest, ProductionConsumesSlotsOnceAndDoesNotRestoreWorkerCapacity) {
    auto g=goods();g.balances.emplace(std::make_pair(a,raw),Quantity(8));
    SettlementService s(registry,cash(),{},g);start(s,1);
    ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
    auto c=process(s);ASSERT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.execute(process(s)).reason,SettlementReason::InsufficientLabor);
    EXPECT_EQ(s.remainingCapacity(worker),Quantity(0));EXPECT_EQ(s.goodsBalance(a,out),Quantity(1));
    const auto slot=s.laborSlots().front();EXPECT_EQ(slot.consumed,Quantity(1));EXPECT_EQ(slot.remaining,Quantity(0));
}
TEST_F(LaborLedgerTest, CloseExpiresUnusedSlotsWithoutRefundAndAdvanceNeedsNewAllocation) {
    SettlementService s(registry,cash(),{},goods());start(s);
    ASSERT_EQ(s.execute(hire(s,a,worker,2,20)).status,SettlementStatus::Succeeded);
    ASSERT_EQ(laborDay(s,LaborDayAction::Close,{},12).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.availableLabor(a),Quantity(0));EXPECT_EQ(s.laborSlots().front().expired,Quantity(2));
    EXPECT_EQ(s.balance(registry.accountFor(worker).id),Money(20));
    ++day;start(s);
    EXPECT_EQ(s.availableLabor(a),Quantity(0));EXPECT_EQ(s.remainingCapacity(worker),Quantity(2));
    EXPECT_EQ(s.execute(process(s)).reason,SettlementReason::InsufficientLabor);
    EXPECT_EQ(s.balance(registry.accountFor(a).id),Money(80));
}
TEST_F(LaborLedgerTest, AdvanceAlsoExpiresSlotsWhenPreviousCloseWasSkipped) {
    SettlementService s(registry,cash(),{},goods());start(s);
    ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
    ++day;start(s);
    EXPECT_EQ(s.availableLabor(a),Quantity(0));EXPECT_EQ(s.laborSlots().front().expired,Quantity(1));
    EXPECT_EQ(s.laborHistory().back().kind,LaborEntryKind::Expired);
}
TEST_F(LaborLedgerTest, CapacitySnapshotCannotBeChangedOrResetAfterAllocation) {
    SettlementService s(registry,cash(),{},goods());start(s,1);
    ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
    // Use current phase to test snapshot semantics independently of time validation.
    EXPECT_EQ(laborDay(s,LaborDayAction::SetCapacity,{{worker,Quantity(9)}},3).reason,SettlementReason::InvalidRequest);
    EXPECT_EQ(laborDay(s,LaborDayAction::SetCapacity,{{worker,Quantity(1)},{owner,Quantity(1)}},3).status,SettlementStatus::Succeeded);
    EXPECT_EQ(s.remainingCapacity(worker),Quantity(0));
    EXPECT_EQ(s.execute(hire(s,b,worker)).reason,SettlementReason::LaborCapacityExceeded);
}
TEST_F(LaborLedgerTest, ExceptionsNeverPublishPayrollSlotsHistoryOrCommandResult) {
    for(auto stage:{SettlementStage::AfterDebit,SettlementStage::AfterCredit,SettlementStage::BeforePublish}) {
        bool enabled=false;id=0;
        SettlementService s(registry,cash(),[&](SettlementStage at){if(enabled && at==stage)throw std::bad_alloc();},goods());
        start(s);auto c=hire(s,a,worker);const auto count=s.processedCount(),version=s.stateVersion();
        enabled=true;EXPECT_THROW(s.execute(c),std::bad_alloc);
        EXPECT_EQ(s.processedCount(),count);EXPECT_EQ(s.stateVersion(),version);EXPECT_TRUE(s.laborSlots().empty());
        EXPECT_TRUE(s.laborHistory().empty());EXPECT_EQ(s.balance(registry.accountFor(a).id),Money(100));
        enabled=false;EXPECT_EQ(s.execute(c).status,SettlementStatus::Succeeded);
    }
}
TEST_F(LaborLedgerTest, ExceptionsDuringConsumptionAndExpiryPreserveCommittedPayroll) {
    for(bool expire:{false,true}) {
        id=0;bool enabled=false;auto g=goods();g.balances.emplace(std::make_pair(a,raw),Quantity(2));
        SettlementService s(registry,cash(),[&](SettlementStage at){if(enabled&&at==SettlementStage::AfterInput)throw std::bad_alloc();},g);
        start(s);ASSERT_EQ(s.execute(hire(s,a,worker)).status,SettlementStatus::Succeeded);
        enabled=true;
        if(expire) EXPECT_THROW(laborDay(s,LaborDayAction::Close,{},12),std::bad_alloc);
        else EXPECT_THROW(s.execute(process(s)),std::bad_alloc);
        EXPECT_EQ(s.availableLabor(a),Quantity(1));EXPECT_EQ(s.laborHistory().size(),1U);
        EXPECT_EQ(s.balance(registry.accountFor(worker).id),Money(10));EXPECT_EQ(s.goodsBalance(a,raw),Quantity(2));
    }
}
TEST_F(LaborLedgerTest, BootstrapRequiresExplicitOwnerCapacityAndCannotDuplicateAcrossBusinesses) {
    auto g=goods();g.labor.emplace(a,Quantity(1));
    EXPECT_THROW((SettlementService(registry,cash(),{},g)),std::invalid_argument);
    g.worker_capacity.emplace(owner,Quantity(1));g.labor.emplace(b,Quantity(1));
    EXPECT_THROW((SettlementService(registry,cash(),{},g)),std::invalid_argument);
}
TEST(LaborDailyTest, ActualDayPaysBeforeProductionAndZeroAbilityDoesNotEarnOrProduce) {
    for(auto cap:{0,1}) {
        std::vector<Person> people(1);people[0].money=0;people[0].daily_income=10;people[0].labor_capacity=cap;
        std::vector<Business> businesses(1);auto& b=businesses[0];b.money=100;b.product="道具";b.price=10;b.daily_production=3;
        Market market;Government gov;LoanProvider lender;std::vector<TradeRoute> routes;
        ASSERT_TRUE(runOwnedDay(people,businesses,market,gov,lender,routes));
        auto runtime=people[0].runtime_goods;
        EXPECT_EQ(b.goodsStock(),cap?3:0);EXPECT_EQ(b.cash(),cap?90:100);
        EXPECT_EQ(runtime->availableLabor(*b.id),0);
        auto slots=runtime->laborSlots();
        if(cap) {ASSERT_EQ(slots.size(),1U);EXPECT_EQ(slots.front().paid_wage,Money(10));EXPECT_EQ(slots.front().consumed,Quantity(1));}
        else EXPECT_TRUE(slots.empty());
    }
}
TEST(LaborRuntimeTest, ProductionNeverImplicitlyAllocatesOwnerWorkEvenOnInvalidRequests) {
    auto registry=std::make_shared<ActorRegistry>(ActorRegistry::fromSpecs({
        {"p","p",ActorKind::Person},{"a","a",ActorKind::Business,"p"},
        {"g","g",ActorKind::Government},{"l","l",ActorKind::Lender}}));
    auto p=registry->actorByKey("p").id,a=registry->actorByKey("a").id;
    GoodsSetup setup;setup.products={ProductId(1)};
    RuntimeGoods runtime(registry,setup,{{"raw",ProductId(1)}});runtime.beginDay();
    ASSERT_TRUE(runtime.startLaborDay({{p,Quantity(1)}}));
    EXPECT_FALSE(runtime.move(a,"raw",0,GoodsFlowKind::Production));
    EXPECT_THROW(runtime.move(a,"raw",-1,GoodsFlowKind::Production),std::invalid_argument);
    EXPECT_THROW(runtime.move(a,"unknown",1,GoodsFlowKind::Production),std::out_of_range);
    EXPECT_FALSE(runtime.move(a,"raw",1,GoodsFlowKind::Production));
    EXPECT_EQ(runtime.remainingCapacity(p),1);EXPECT_TRUE(runtime.laborSlots().empty());EXPECT_TRUE(runtime.laborHistory().empty());
    ASSERT_TRUE(runtime.ownerWork(a));ASSERT_TRUE(runtime.move(a,"raw",1,GoodsFlowKind::Production));
    EXPECT_EQ(runtime.remainingCapacity(p),0);EXPECT_EQ(runtime.balance(a,"raw"),1);
}

TEST_F(LaborLedgerTest, RecentLaborMatchesFullHistoryAcrossDaysAndPageBoundaries) {
    SettlementService service(registry, cash(), {}, goods());
    EXPECT_TRUE(service.recentLabor(0).empty());
    for (day = 1; day <= 40; ++day) {
        start(service);
        ASSERT_EQ(service.execute(hire(service, a, worker, 1, 1)).status, SettlementStatus::Succeeded);
        ASSERT_EQ(laborDay(service, LaborDayAction::Close, {}, 12).status, SettlementStatus::Succeeded);
    }
    const auto full = service.laborHistory();
    ASSERT_GT(full.size(), 64U);
    for (unsigned first : {0, 1, 2, 32, 33, 34, 40, 41}) {
        const auto recent = service.recentLabor(first);
        std::size_t index = 0;
        for (const auto& entry : full) {
            if (entry.time.day < first) continue;
            ASSERT_LT(index, recent.size());
            EXPECT_EQ(recent[index].command_id, entry.command_id);
            EXPECT_EQ(recent[index].time.day, entry.time.day);
            EXPECT_EQ(recent[index].kind, entry.kind);
            EXPECT_EQ(recent[index].worker, entry.worker);
            EXPECT_EQ(recent[index].employer, entry.employer);
            ++index;
        }
        EXPECT_EQ(index, recent.size());
    }
}
