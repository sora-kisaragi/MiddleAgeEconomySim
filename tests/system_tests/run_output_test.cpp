#include "circulation/fixture.h"
#include "system/run_output.h"

#include <gtest/gtest.h>
#include <chrono>
#include <fstream>
#include <iterator>

using namespace economy;

TEST(RunOutputTest, OutputFailureKeepsTheCommittedDayAndItsJournal) {
    const auto temp = std::filesystem::temp_directory_path();
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = temp / ("maes-output-" + std::to_string(nonce));
    RunOutput output(path, "balanced", 1);
    struct Cleanup {
        const std::filesystem::path& path;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } cleanup{path};
    const auto fixture = circulation::fourPersonFixture();
    const auto setup = fixture.goodsSetup();
    const auto government = fixture.registry.institution(ActorKind::Government);
    output.writeOpening(fixture.registry, fixture.product_labels, fixture.opening_cash, setup, {}, {}, 1000);
    RuntimeGoods runtime(fixture.registry, setup, fixture.product_labels, fixture.opening_cash, fixture.fiscal);
    runtime.startJournal(std::make_shared<SettlementJournal>(output.journalPath()), "balanced");
    runtime.journalDayStarted(1);
    runtime.beginDay();
    std::map<ActorId, Quantity> capacities;
    CommittedDayData data;
    for (const auto& row : fixture.settings.values().life) {
        capacities.emplace(row.first, Quantity(4));
        data.next_labor_capacity.emplace(row.first, Quantity(4));
        data.satisfaction.emplace(row.first, 60);
    }
    for (auto product : setup.products) data.reference_prices.emplace(product, Money(1));
    ASSERT_TRUE(runtime.startLaborDay(capacities));
    runtime.closeLaborDay();
    runtime.journalDayCommitted(1, data);
    output.started(1);

    ASSERT_TRUE(std::filesystem::create_directory(path / "day-1.part"));
    EXPECT_THROW(output.writeCommitted(1, fixture.registry, runtime, data), std::runtime_error);
    EXPECT_TRUE(output.outputFailed());
    EXPECT_FALSE(std::filesystem::exists(path / "day-1"));
    output.finish("simulated output collision");

    std::ifstream manifest(path / "manifest.json", std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(manifest)), {});
    EXPECT_NE(bytes.find("\"last_committed_day\":\"1\""), std::string::npos);
    EXPECT_NE(bytes.find("\"last_exported_day\":\"0\""), std::string::npos);
    EXPECT_NE(bytes.find("\"simulation_status\":\"complete\""), std::string::npos);
    EXPECT_NE(bytes.find("\"output_status\":\"failed\""), std::string::npos);
    EXPECT_NE(bytes.find("simulated output collision"), std::string::npos);

    SettlementService replay(fixture.registry, fixture.opening_cash, {}, setup, fixture.fiscal);
    JournalReader reader(output.journalPath());
    EXPECT_EQ(replay.recoverJournal(reader, "balanced").last_committed_day, 1U);
    EXPECT_EQ(replay.totalCash(), Money(400));
    EXPECT_EQ(replay.balance(fixture.registry.accountFor(government).id), Money(0));
}
