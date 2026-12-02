#include "core/settlement_service.h"
#include "system/simulation.h"
#include "../../src/journal_wire.h"
#include "../../src/settlement_history.h"

#include <gtest/gtest.h>
#include <chrono>
#include <fstream>
#include <iterator>

using namespace economy;

namespace {

class TempJournalPath {
public:
    TempJournalPath() {
        const auto number = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto temporary = std::filesystem::temp_directory_path();
        for (int retry = 0; retry < 100; ++retry) {
            path = temporary / ("maes-journal-test-" + std::to_string(number) + "-" + std::to_string(retry));
            if (std::filesystem::create_directory(path)) return;
        }
        throw std::runtime_error("cannot reserve journal test directory");
    }
    ~TempJournalPath() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    std::filesystem::path path;
};

struct JournalFixture {
    ActorRegistry registry = ActorRegistry::fromSpecs({
        {"a", "a", ActorKind::Person}, {"b", "b", ActorKind::Person},
        {"government", "government", ActorKind::Government}, {"lender", "lender", ActorKind::Lender}});
    ActorId a = registry.actorByKey("a").id;
    ActorId b = registry.actorByKey("b").id;
    ActorId government = registry.institution(ActorKind::Government);
    AccountId source = registry.accountFor(a).id;
    AccountId recipient = registry.accountFor(b).id;
    std::map<AccountId, Money> cash{{source, Money(100)}};

    CashTransferCommand transfer(std::uint64_t id = 1, std::uint64_t version = 0, std::uint64_t day = 1,
                                 std::uint64_t sequence = 1, std::int64_t amount = 25) const {
        return {CommandId(id), std::string(64, id == 1 ? 'a' : 'b'), version, GameTime(day, 2, sequence),
                a, a, source, {{recipient, Money(amount)}}};
    }
    LaborDayCommand labor(std::uint64_t id, std::uint64_t version, std::uint64_t day, unsigned phase,
                          std::uint64_t sequence, LaborDayAction action) const {
        return {CommandId(id), std::string(64, 'c'), version, GameTime(day, phase, sequence),
                government, {}, action, {}};
    }
};

std::string readBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void writeBytes(const std::filesystem::path& path, const std::string& data) {
    std::ofstream output(path, std::ios::binary);
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!output) throw std::runtime_error("cannot write damaged fixture");
}

} // namespace

TEST(SettlementJournalTest, RegistryMetadataCacheStillChecksReplacementsAndChanges) {
    const TempJournalPath temporary;
    auto fixture = JournalFixture{};
    const auto shop = fixture.registry.addBusiness("store", "store", fixture.a, true);
    auto equal_registry = JournalFixture{}.registry;
    EXPECT_EQ(equal_registry.addBusiness("store", "store", fixture.a, true), shop);

    SettlementService service(fixture.registry, fixture.cash);
    const auto path = temporary.path / "registry.journal";
    service.startJournal(std::make_shared<SettlementJournal>(path), "registry");
    fixture.registry = equal_registry;
    EXPECT_NO_THROW(service.journalDayStarted(1));
    const auto before_close = readBytes(path);
    fixture.registry.closeBusiness(shop);
    EXPECT_THROW(service.execute(fixture.transfer()), std::runtime_error);
    EXPECT_EQ(readBytes(path), before_close);
    EXPECT_EQ(service.balance(fixture.source), Money(100));
}

TEST(SettlementJournalTest, MapDeltaKeepsVersionOneValueAndRemovalOrdering) {
    const std::map<int, Money> before = {{1, Money(10)}, {2, Money(20)}, {4, Money(40)}, {7, Money(70)}};
    const std::map<int, Money> after = {{2, Money(20)}, {3, Money(30)}, {4, Money(41)}, {8, Money(80)}};
    journal_wire::Writer output;
    journal_wire::mapDelta(output, before, after);

    journal_wire::Reader encoded(output.bytes());
    using Delta = std::vector<std::pair<int, std::optional<Money>>>;
    const auto expected = Delta{{3, Money(30)}, {4, Money(41)}, {8, Money(80)},
                                {1, std::nullopt}, {7, std::nullopt}};
    EXPECT_EQ(encoded.get<Delta>(), expected);
    EXPECT_NO_THROW(encoded.end());
}

TEST(SettlementJournalTest, RecordPagesPreserveReadHistoryAndWireDeltas) {
    SettlementRecordPages<OrderId, int> published;
    const OrderId first(1), second_page(129), added(130);
    published.emplace(first, 5);
    published.emplace(second_page, 6);
    auto candidate = published;
    candidate.edit(first) = 9;
    candidate.emplace(added, 8);
    EXPECT_EQ(published.at(first), 5);
    EXPECT_EQ(published.at(second_page), 6);
    EXPECT_EQ(published.find(added), nullptr);
    EXPECT_EQ(candidate.at(first), 9);

    journal_wire::Writer old_format, paged;
    const std::map<OrderId, int> before{{first, 5}, {second_page, 6}};
    const std::map<OrderId, int> after{{first, 9}, {second_page, 6}, {added, 8}};
    journal_wire::mapDelta(old_format, before, after);
    journal_wire::mapDelta(paged, published, candidate);
    EXPECT_EQ(paged.bytes(), old_format.bytes());
}

TEST(SettlementJournalTest, CandidateHistoryKeepsPublishedPagesAndOrdering) {
    SettlementHistory<int> history;
    for (int event = 0; event < 70; ++event) history.push_back(event);
    const auto first_published = history.beginFrom(63);
    auto candidate = history;
    candidate.mutableBack() = -69;
    EXPECT_EQ(history.back(), 69);
    EXPECT_EQ(candidate.back(), -69);
    candidate.mutableBack() = 69;
    for (int event = 70; event < 140; ++event) candidate.push_back(event);

    EXPECT_EQ(history.size(), 70U);
    EXPECT_EQ(history.back(), 69);
    EXPECT_EQ(*first_published, 63);
    EXPECT_EQ(*history.rbegin(), 69);
    EXPECT_EQ(candidate.size(), 140U);
    EXPECT_EQ(*candidate.beginFrom(64), 64);
    EXPECT_EQ(*candidate.rbegin(), 139);
    const auto all = candidate.copyEntries();
    for (int event = 0; event < 140; ++event) EXPECT_EQ(all.at(event), event);
    const auto recent = candidate.copyRecentSuffix([](int event) { return event >= 63; });
    EXPECT_EQ(recent, std::vector<int>(all.begin() + 63, all.end()));
    candidate.push_back(1);
    candidate.push_back(140);
    const auto after_old_entry = candidate.copyRecentSuffix([](int event) { return event >= 63; });
    EXPECT_EQ(after_old_entry, std::vector<int>{140});
}

TEST(SettlementJournalTest, DatePagesKeepPriorSlotsAndVersionOneOrder) {
    using Key = std::tuple<std::uint64_t, ActorId, ActorId>;
    const Key first{1, ActorId(4), ActorId(2)};
    const Key second{2, ActorId(1), ActorId(2)};
    const Key added{2, ActorId(1), ActorId(3)};
    SettlementRecordPages<Key, Quantity, SettlementDatePage> original;
    original.emplace(second, Quantity(2));
    original.emplace(first, Quantity(3));
    auto candidate = original;
    candidate.edit(second) = Quantity(1);
    candidate.emplace(added, Quantity(4));
    EXPECT_EQ(original.page(2).at(second), Quantity(2));
    EXPECT_EQ(candidate.page(1).at(first), Quantity(3));
    EXPECT_TRUE(candidate.page(3).empty());

    journal_wire::Writer flat_wire, paged_wire;
    const std::map<Key, Quantity> flat_before{{first, Quantity(3)}, {second, Quantity(2)}};
    const std::map<Key, Quantity> flat_after{{first, Quantity(3)}, {second, Quantity(1)}, {added, Quantity(4)}};
    journal_wire::mapDelta(flat_wire, flat_before, flat_after);
    journal_wire::mapDelta(paged_wire, original, candidate);
    EXPECT_EQ(paged_wire.bytes(), flat_wire.bytes());
}

TEST(SettlementJournalTest, FailureAtEveryPublicationBoundaryReplaysOnlyCompleteRecords) {
    for (auto stage : {JournalStage::BeforeWrite, JournalStage::AfterFrameHeader, JournalStage::BeforeSync,
                       JournalStage::AfterSync, JournalStage::BeforeStatePublish, JournalStage::AfterStatePublish}) {
        SCOPED_TRACE(static_cast<int>(stage));
        const TempJournalPath temporary;
        const auto path = temporary.path / "fault.journal";
        const JournalFixture f;
        const auto request = f.transfer();
        bool injecting = false;
        {
            SettlementService service(f.registry, f.cash);
            auto writer = std::make_shared<SettlementJournal>(path, [&](JournalStage current) {
                if (injecting && stage == current) throw std::runtime_error("injected journal fault");
            });
            service.startJournal(writer, "fault");
            service.journalDayStarted(1);
            injecting = true;
            if (stage == JournalStage::BeforeWrite || stage == JournalStage::AfterFrameHeader) {
                EXPECT_THROW({
                    try {
                        service.execute(request);
                    } catch (const JournalOutcomeUnknown&) {
                        ADD_FAILURE() << "incomplete frame must not report an uncertain committed result";
                        throw;
                    }
                }, std::runtime_error);
            } else {
                EXPECT_THROW(service.execute(request), JournalOutcomeUnknown);
            }
            const bool in_memory = stage == JournalStage::AfterStatePublish;
            EXPECT_EQ(service.balance(f.source), Money(in_memory ? 75 : 100));
            EXPECT_EQ(service.balance(f.recipient), Money(in_memory ? 25 : 0));
            EXPECT_EQ(service.processedCount(), in_memory ? 1U : 0U);
            injecting = false;
            EXPECT_THROW(service.execute(f.transfer(2, service.stateVersion(), 1, 2)), std::runtime_error);
            EXPECT_EQ(service.totalCash(), Money(100));
        }
        const auto original = readBytes(path);
        SettlementService restored(f.registry, f.cash);
        JournalReader reader(path);
        const auto recovery = restored.recoverJournal(reader, "fault");
        const bool complete = stage != JournalStage::BeforeWrite && stage != JournalStage::AfterFrameHeader;
        EXPECT_EQ(recovery.last_committed_day, 0U);
        EXPECT_EQ(recovery.incomplete_day, 1U);
        EXPECT_EQ(recovery.partial_tail, stage == JournalStage::AfterFrameHeader);
        EXPECT_EQ(recovery.records, complete ? 3U : 2U);
        EXPECT_EQ(restored.balance(f.recipient), Money(complete ? 25 : 0));
        EXPECT_EQ(restored.processedCount(), complete ? 1U : 0U);
        if (complete) {
            EXPECT_EQ(restored.execute(request).status, SettlementStatus::Succeeded);
            EXPECT_EQ(restored.balance(f.recipient), Money(25));
            EXPECT_EQ(restored.processedCount(), 1U);
        }
        EXPECT_EQ(readBytes(path), original);
    }
}

TEST(SettlementJournalTest, PreservesCommittedDayAndCompleteCommandsOfNextIncompleteDay) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "partial.journal";
    const JournalFixture f;
    const auto first = f.transfer(1, 1, 1, 2);
    const auto second = f.transfer(4, 3, 2, 1, 5);
    {
        SettlementService service(f.registry, f.cash);
        service.startJournal(std::make_shared<SettlementJournal>(path), "partial");
        EXPECT_THROW(service.execute(first), std::runtime_error);
        service.journalDayStarted(1);
        ASSERT_EQ(service.execute(f.labor(2, 0, 1, 1, 1, LaborDayAction::Advance)).status,
                  SettlementStatus::Succeeded);
        ASSERT_EQ(service.execute(first).status, SettlementStatus::Succeeded);
        EXPECT_THROW(service.journalDayCommitted(1), std::runtime_error);
        ASSERT_EQ(service.execute(f.labor(3, 2, 1, 12, 3, LaborDayAction::Close)).status,
                  SettlementStatus::Succeeded);
        CommittedDayData day;
        day.next_labor_capacity.emplace(f.a, Quantity(7));
        day.satisfaction.emplace(f.a, 60);
        service.journalDayCommitted(1, day);
        service.journalDayStarted(2);
        ASSERT_EQ(service.execute(second).status, SettlementStatus::Succeeded);
    }
    JournalReader reader(path);
    SettlementService rebuilt(f.registry, f.cash);
    const auto result = rebuilt.recoverJournal(reader, "partial");
    EXPECT_EQ(result.last_committed_day, 1U);
    EXPECT_EQ(result.incomplete_day, 2U);
    EXPECT_FALSE(result.partial_tail);
    EXPECT_EQ(result.records, 8U);
    ASSERT_TRUE(result.last_day_data);
    EXPECT_EQ(result.last_day_data->next_labor_capacity.at(f.a), Quantity(7));
    EXPECT_EQ(result.last_day_data->satisfaction.at(f.a), 60);
    EXPECT_EQ(rebuilt.balance(f.recipient), Money(30));
    EXPECT_EQ(rebuilt.execute(second).amount, Money(5));
    EXPECT_EQ(rebuilt.balance(f.recipient), Money(30));
}

TEST(SettlementJournalTest, RejectsChecksumAndSemanticCorruptionWithoutPublishingPartialReplay) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "valid.journal";
    const auto mid_record = temporary.path / "checksum.journal";
    const auto bad_delta = temporary.path / "invalid-delta.journal";
    const JournalFixture f;
    {
        SettlementService service(f.registry, f.cash);
        service.startJournal(std::make_shared<SettlementJournal>(path), "valid");
        service.journalDayStarted(1);
        ASSERT_EQ(service.execute(f.transfer()).status, SettlementStatus::Succeeded);
        ASSERT_EQ(service.execute(f.transfer(2, 1, 1, 2)).status, SettlementStatus::Succeeded);
    }
    const auto original = readBytes(path);
    auto checksum = original;
    const auto index = checksum.find(std::string(64, 'b'));
    ASSERT_NE(index, std::string::npos);
    checksum[index] = 'c';
    writeBytes(mid_record, checksum);

    JournalReader valid(path);
    {
        SettlementJournal writer(bad_delta);
        while (auto item = valid.next()) {
            if (item->event_id.value() == 4) item->payload.back() ^= 1;
            writer.append(item->kind, item->payload);
        }
    }
    for (const auto& invalid : {mid_record, bad_delta}) {
        const auto before = readBytes(invalid);
        SettlementService restored(f.registry, f.cash);
        JournalReader reader(invalid);
        EXPECT_THROW(restored.recoverJournal(reader, "valid"), std::runtime_error);
        EXPECT_EQ(restored.stateVersion(), 0U);
        EXPECT_EQ(restored.processedCount(), 0U);
        EXPECT_EQ(restored.balance(f.source), Money(100));
        EXPECT_EQ(restored.balance(f.recipient), Money(0));
        EXPECT_EQ(readBytes(invalid), before);
    }
    EXPECT_EQ(readBytes(path), original);
}

TEST(SettlementJournalTest, ExistingJournalIsNeverTruncatedAndOpeningConfigurationMustMatch) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "opening.journal";
    const JournalFixture f;
    {
        SettlementService service(f.registry, f.cash);
        service.startJournal(std::make_shared<SettlementJournal>(path), "original");
    }
    const auto before = readBytes(path);
    EXPECT_THROW(SettlementJournal writer(path), std::system_error);
    JournalReader reader(path);
    SettlementService restored(f.registry, f.cash);
    EXPECT_THROW(restored.recoverJournal(reader, "other scenario"), std::runtime_error);
    EXPECT_EQ(restored.processedCount(), 0U);
    EXPECT_EQ(readBytes(path), before);
}

TEST(SettlementJournalTest, RecoveredCommandRejectionKeepsOriginalResultOnce) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "reject.journal";
    const JournalFixture f;
    const auto large = f.transfer(1, 0, 1, 1, 101);
    {
        SettlementService service(f.registry, f.cash);
        service.startJournal(std::make_shared<SettlementJournal>(path), "reject");
        service.journalDayStarted(1);
        EXPECT_EQ(service.execute(large).reason, SettlementReason::InsufficientFunds);
        EXPECT_EQ(service.execute(large).reason, SettlementReason::InsufficientFunds);
        EXPECT_EQ(service.processedCount(), 1U);
    }
    const auto before = readBytes(path);
    JournalReader reader(path);
    SettlementService restored(f.registry, f.cash);
    EXPECT_EQ(restored.recoverJournal(reader, "reject").records, 3U);
    EXPECT_EQ(restored.execute(large).reason, SettlementReason::InsufficientFunds);
    auto different = large;
    different.payments[0].amount = Money(50);
    EXPECT_EQ(restored.execute(different).reason, SettlementReason::IdConflict);
    EXPECT_EQ(restored.stateVersion(), 0U);
    EXPECT_EQ(restored.processedCount(), 1U);
    EXPECT_EQ(restored.balance(f.recipient), Money(0));
    EXPECT_EQ(readBytes(path), before);
}

TEST(SettlementJournalTest, RefusesASecondOpeningAndRegistryMutation) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "registry.journal";
    JournalFixture f;
    auto writer = std::make_shared<SettlementJournal>(path);
    SettlementService service(f.registry, f.cash);
    service.startJournal(writer, "registry");
    SettlementService another(f.registry, f.cash);
    EXPECT_THROW(another.startJournal(writer, "registry"), std::invalid_argument);
    const auto before = readBytes(path);
    f.registry.addBusiness("extra", "extra", f.a, false);
    EXPECT_THROW(service.journalDayStarted(1), std::runtime_error);
    EXPECT_EQ(readBytes(path), before);
}

TEST(SettlementJournalTest, ActualDailyDriverPropagatesUncertainCommitForRecovery) {
    const TempJournalPath temporary;
    const auto path = temporary.path / "daily-unknown.journal";
    JournalFixture f;
    const auto shop = f.registry.addBusiness("farm", "farm", f.a, true);
    const ProductId wheat(1);
    GoodsSetup setup;
    setup.products.insert(wheat);
    setup.food_units.emplace(wheat, Quantity(1));
    const std::map<std::string, ProductId> products{{"小麦", wheat}};
    bool arm = false;
    {
        auto runtime = std::make_shared<RuntimeGoods>(f.registry, setup, products, f.cash);
        auto journal = std::make_shared<SettlementJournal>(path, [&](JournalStage point) {
            if (arm && point == JournalStage::AfterSync) throw std::runtime_error("lost settlement response");
        });
        runtime->startJournal(journal, "daily");
        runtime->journalDayStarted(1);
        std::vector<Person> population(1);
        population.front().id = f.a;
        population.front().runtime_goods = runtime;
        std::vector<Business> businesses(1);
        businesses.front().id = shop;
        businesses.front().product = "小麦";
        businesses.front().price = 10;
        businesses.front().runtime_goods = runtime;
        Government government;
        government.id = f.government;
        government.runtime_goods = runtime;
        LoanProvider lender;
        lender.id = f.registry.institution(ActorKind::Lender);
        lender.runtime_goods = runtime;
        Market market;
        market.bindGoods(runtime);
        std::vector<TradeRoute> routes;
        arm = true;
        EXPECT_THROW(simulateDay(population, businesses, market, government, lender, routes),
                     JournalOutcomeUnknown);
    }
    SettlementService recovered(f.registry, f.cash, {}, setup);
    JournalReader reader(path);
    const auto status = recovered.recoverJournal(reader, "daily");
    EXPECT_EQ(status.last_committed_day, 0U);
    EXPECT_EQ(status.incomplete_day, 1U);
    EXPECT_EQ(recovered.stateVersion(), 1U);
    EXPECT_EQ(recovered.processedCount(), 1U);
}
