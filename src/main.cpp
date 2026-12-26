#include <iostream>
#include <fstream>
#include <memory>
#include <filesystem>
#include <csignal>
#include <algorithm>
#include "system/runtime_timeline.h"
#include "system/daily_csv_writer.h"
#include "system/run_output.h"
#include "system/run_report.h"
#include "system/simulation.h"
#include "market/price_index.h"
#include "system/simulation_options.h"
#include "core/actor_registry.h"
#include "core/product_catalog.h"
#include "run_output_files.h"
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
#include "circulation/configured_village.h"
#endif

namespace {
volatile std::sig_atomic_t stop_signal = 0;
void requestStop(int signal) { stop_signal = signal; }

bool sameOrDescendant(const std::filesystem::path& parent, const std::filesystem::path& path) {
    return std::mismatch(parent.begin(), parent.end(), path.begin(), path.end()).first == parent.end();
}

void validateArchiveTimeline(const SimulationOptions& options) {
    namespace fs = std::filesystem;
    if (options.run_directory.empty() || options.timeline_path.empty()) return;
    const auto run = fs::weakly_canonical(fs::absolute(options.run_directory));
    const auto trace = fs::weakly_canonical(fs::absolute(options.timeline_path));
    if (sameOrDescendant(run, trace) || sameOrDescendant(trace, run)) {
        throw std::invalid_argument("Runtime timeline must be separate from the run directory");
    }
    // Check both entries before opening the diagnostic stream; preserve existing
    // archives/diagnostics, including dangling symlinks.
    if (fs::exists(fs::symlink_status(options.run_directory))) {
        throw std::invalid_argument("Run directory already exists");
    }
    if (fs::exists(fs::symlink_status(options.timeline_path))) {
        throw std::invalid_argument("Archive runtime timeline output already exists");
    }
}
}

int main(int argc, char* argv[]) {
    bool simulation_started = false;
    std::unique_ptr<economy::RunOutput> run_output;
    const auto finishAfterFailure = [&](const std::string& reason, bool uncertain = false) {
        if (!run_output) return;
        try {
            run_output->finish(reason, uncertain);
        } catch (const std::exception& output_error) {
            std::cerr << "output manifest error in " << run_output->directory().string()
                      << ": " << output_error.what() << '\n';
        }
    };
    try {
        std::vector<std::string> arguments;
        for (int index = 1; index < argc; ++index) arguments.emplace_back(argv[index]);
        const auto options = parseSimulationOptions(arguments);
        if (options.help) {
            std::cout << "Usage: MiddleAgeEconomySim [--scenario demo|balanced|shortage|oversupply|village-fixture|village-shortage|village-control|village-wheat-shock|village-standard] [--days 1..10000] [--stop-on-impairment] [--village-config PATH --seed N --village-condition B0|S50|D150|O150|SD|L20|PMIN|PFIX] [--csv PATH] [--timeline PATH] [--journal PATH | --recover-journal PATH | --run-dir DIR]\n";
            std::cout << "       MiddleAgeEconomySim --regenerate-report DIR [--report-out PATH]\n";
            std::cout << "       MiddleAgeEconomySim --inspect-personality --scenario village-standard --village-config PATH --seed N\n";
            std::cout << "build_revision=" << ECONOMY_BUILD_REVISION << '\n';
            return 0;
        }
        if (!options.report_directory.empty()) {
            const auto run = std::filesystem::path(options.report_directory);
            const auto target = options.report_output.empty()
                ? run / "report.html" : std::filesystem::path(options.report_output);
            const auto singleLine = [](std::string text) {
                for (auto& c : text) {
                    if (c == '\n' || c == '\r') c = ' ';
                }
                return text;
            };
            try {
                const auto result = economy::regenerateReport(run, target);
                std::cout << "simulation_status=" << result.simulation_status
                          << "\nreport_status=complete\nlast_committed_day=" << result.committed_days
                          << "\nincluded_days=" << result.included_days
                          << "\nexit_reason=" << singleLine(result.exit_reason)
                          << "\noutput=" << result.saved_path.string() << '\n';
                return 0;
            } catch (const economy::ReportPublicationError& error) {
                std::cerr << "simulation_status=" << error.archive().simulation_status
                          << "\nexit_reason=" << singleLine(error.archive().exit_reason)
                          << "\nreport_status=failed\noutput=" << target.string()
                          << "\nreason=" << singleLine(error.what()) << '\n';
                return 4;
            } catch (const std::exception& error) {
                std::cerr << "report_status=failed\noutput=" << target.string()
                          << "\nreason=" << error.what() << '\n';
                return 4;
            }
        }
        validateArchiveTimeline(options);
        const bool controlled_fixture = options.scenario == "village-control" || options.scenario == "village-wheat-shock";
        const bool standard_scenario = options.scenario == "village-standard";
        const bool village_scenario = standard_scenario || controlled_fixture || options.scenario == "village-fixture" ||
            options.scenario == "village-shortage";
        if (options.stop_on_impairment && !village_scenario) {
            throw std::invalid_argument("impairment stopping requires a configured village scenario");
        }
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
        using economy::Money;
        if (options.inspect_personality) {
            std::vector<economy::PersonalityDraw> draws;
            const auto input = economy::circulation::loadStandardVillage(options.village_config, *options.seed, &draws);
            std::cout << "seed,actor_id,day,phase,trait,ordinal,raw,accepted,trait_value\n";
            for (const auto& draw : draws) {
                std::cout << draw.seed << ',' << draw.actor.value() << ",0,0,"
                          << economy::traitKeys().at(static_cast<std::size_t>(draw.trait)) << ','
                          << draw.ordinal << ',' << draw.raw << ',' << draw.accepted << ',';
                if (draw.accepted) {
                    std::cout << input.fixture.registry.actor(draw.actor).personality.value().get(draw.trait);
                }
                std::cout << '\n';
            }
            std::cout.flush();
            if (!std::cout) throw std::runtime_error("Cannot write personality diagnostic CSV");
            return 0;
        }
        const bool shortage_fixture = options.scenario == "village-shortage";
        using economy::circulation::VillageExercise;
        const auto exercise = !controlled_fixture ? VillageExercise::FreeMarket :
            options.scenario == "village-control" ? VillageExercise::Control : VillageExercise::WheatShock;
        std::unique_ptr<economy::circulation::ConfiguredVillage> village;
        if (standard_scenario) {
            village = std::make_unique<economy::circulation::ConfiguredVillage>(
                economy::circulation::loadStandardVillage(options.village_config, *options.seed),
                economy::circulation::villageCondition(options.village_condition.empty() ? "B0" : options.village_condition));
        } else if (village_scenario) {
            village = std::make_unique<economy::circulation::ConfiguredVillage>(
                Money(shortage_fixture ? 0 : 25), Money(controlled_fixture ? 1000 : shortage_fixture ? 0 : 100), exercise);
        }
#else
        if (village_scenario) throw std::invalid_argument("fixture unavailable in fault-test executable");
#endif
        std::ofstream csv_file;
        std::ofstream timeline_file;
        std::unique_ptr<RuntimeTimeline> timeline;
        const std::vector<std::string> outputs{options.csv_path, options.timeline_path, options.journal_path};
        for (std::size_t i = 0; i < outputs.size(); ++i) {
            if (outputs[i].empty()) continue;
            const auto first = std::filesystem::weakly_canonical(outputs[i]);
            for (std::size_t j = 0; j < i; ++j) {
                if (outputs[j].empty()) continue;
                const auto other = std::filesystem::weakly_canonical(outputs[j]);
                if (first == other || (std::filesystem::exists(first) && std::filesystem::exists(other) &&
                                       std::filesystem::equivalent(first, other))) {
                    throw std::runtime_error("Observation, timeline and journal paths must differ");
                }
            }
        }
        if (!options.journal_path.empty() && std::filesystem::exists(options.journal_path)) {
            throw std::invalid_argument("Journal output already exists");
        }
        std::unique_ptr<DailyCsvWriter> csv_writer;
        if (!options.csv_path.empty()) {
            csv_file.open(options.csv_path);
            if (!csv_file) throw std::runtime_error("Cannot open daily observation CSV: " + options.csv_path);
            csv_writer = std::make_unique<DailyCsvWriter>(csv_file);
        }
        // 初期化
        Market market;
        market.setPriceVolatility(0.1f);  // 価格変動性を設定
        
        // 政府とローンプロバイダーの初期化
        Government government;
        government.setOpeningCash(1000);        // 初期資金
        government.approval_rating = 75.0f;  // 初期支持率
        
        LoanProvider loan_provider;
        loan_provider.setOpeningCash(5000);  // 融資可能資金
    
    // 貿易ルートの設定
    std::vector<TradeRoute> trade_routes;
    TradeRoute mainRoute;
    mainRoute.from_location_id = 1;
    mainRoute.to_location_id = 2;
    mainRoute.goods["小麦"] = 10;
    mainRoute.goods["パン"] = 5;
    mainRoute.travel_time = 3;
    if (options.scenario == "demo") trade_routes.push_back(mainRoute);
    
    std::vector<Person> people;
    Person farmer;
    farmer.name = "農夫";
    farmer.job = "農業";
    farmer.setDailyIncome(50);
    farmer.setDailyExpense(30);
    people.push_back(farmer);
    
    Person merchant;
    merchant.name = "商人";
    merchant.job = "商売";
    merchant.setDailyIncome(80);
    merchant.setDailyExpense(40);
    people.push_back(merchant);
    
    std::vector<Business> businesses;
    Business farm;
    farm.product = "小麦";
    farm.daily_production = 10;
    farm.price = options.scenario == "demo" ? 5 : 10;
    if (options.scenario == "balanced") farm.daily_production = 2;
    if (options.scenario == "shortage") farm.daily_production = 1;
    farm.setOpeningCash(1000);
    businesses.push_back(farm);
    
    Business bakery;
    bakery.product = "パン";
    bakery.daily_production = 5;
    bakery.price = 10;
    bakery.setOpeningCash(1000);
    if (options.scenario == "demo") businesses.push_back(bakery);

    // Resolve sample actors through the registry so the runtime model keeps
    // the same typed identity assigned by the deterministic registry.
    std::vector<economy::ActorSpec> actor_specs = {
        {"business:farm", "農場直売店", economy::ActorKind::Business, "person:farmer", true},
        {"institution:government", "政府", economy::ActorKind::Government},
        {"institution:lender", "金貸", economy::ActorKind::Lender},
        {"person:farmer", "農夫", economy::ActorKind::Person},
        {"person:merchant", "商人", economy::ActorKind::Person}};
    if (options.scenario == "demo") {
        actor_specs.emplace_back("business:bakery", "パン工房", economy::ActorKind::Business,
                                 "person:merchant", true);
    }
    const auto legacy_registry = economy::ActorRegistry::fromSpecs(actor_specs);
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
    if (village) village->initialize(people, businesses, government, loan_provider, market);
    const auto& actor_registry = village ? village->fixture().registry : legacy_registry;
#else
    const auto& actor_registry = legacy_registry;
#endif
    if (!options.timeline_path.empty()) {
        if (options.run_directory.empty()) {
            timeline_file.open(options.timeline_path);
        } else {
            // Claim the new path without truncating an existing diagnostic,
            // even if another archive run claims it after path validation.
            economy::run_files::saveNewFile(options.timeline_path, "");
            timeline_file.open(options.timeline_path, std::ios::out | std::ios::app);
        }
        if (!timeline_file) throw std::runtime_error("Cannot open runtime timeline CSV: " + options.timeline_path);
        std::vector<economy::ActorId> ids;
        for (std::size_t id = 1; id <= actor_registry.actorCount(); ++id) ids.emplace_back(id);
        timeline = std::make_unique<RuntimeTimeline>(timeline_file, std::move(ids));
    }
    const auto actor_id = [&](const std::string& key) {
        return actor_registry.actorByKey(key).id;
    };
    if (!village_scenario) {
        government.id = actor_id("institution:government");
        loan_provider.id = actor_id("institution:lender");
        people[0].id = actor_id("person:farmer");
        people[1].id = actor_id("person:merchant");
        businesses[0].id = actor_id("business:farm");
        if (options.scenario == "demo") {
            businesses[1].id = actor_id("business:bakery");
        }
    }

    // Import once. Legacy stock/inventory remain initialization-only fields.
    const auto catalog = economy::bindProductIds({{"wheat", "小麦"}, {"bread", "パン"}});
    std::map<std::string, economy::ProductId> product_ids;
    economy::GoodsSetup goods_setup;
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
    if (village) {
        product_ids = village->fixture().product_labels;
        goods_setup = village->goodsSetup();
    } else
#endif
    {
        for (const auto& business : businesses) {
            product_ids.emplace(business.product, catalog.at(business.product));
        }
        for (const auto& person : people) for (const auto& item : person.inventory) {
            product_ids.emplace(item, catalog.at(item));
        }
        for (const auto& row : product_ids) goods_setup.products.insert(row.second);
        if(product_ids.count("小麦")) goods_setup.food_units.emplace(product_ids.at("小麦"),economy::Quantity(1));
        if(product_ids.count("パン")) goods_setup.food_units.emplace(product_ids.at("パン"),economy::Quantity(2));
        for (const auto& business : businesses) {
            goods_setup.balances.emplace(std::make_pair(business.id.value(), product_ids.at(business.product)),
                                         economy::Quantity(business.stock));
        }
        for (const auto& person : people) for (const auto& item : person.inventory) {
            const auto key = std::make_pair(person.id.value(), product_ids.at(item));
            auto it = goods_setup.balances.find(key);
            const auto before = it == goods_setup.balances.end() ? economy::Quantity(0) : it->second;
            goods_setup.balances.insert_or_assign(key, before.add(economy::Quantity(1)));
        }
    }
    std::map<economy::AccountId, economy::Money> opening_cash;
    const auto allocate = [&](const Agent& agent) {
        if (!opening_cash.emplace(actor_registry.accountFor(agent.id.value()).id, economy::Money(agent.cash())).second)
            throw std::invalid_argument("duplicate initial cash allocation");
    };
    for (const auto& person : people) allocate(person);
    for (const auto& business : businesses) allocate(business);
    allocate(government); allocate(loan_provider);
    auto tax_basis_points = static_cast<std::int64_t>(government.tax_rate) * 100;
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
    if (village) tax_basis_points = village->fixture().fiscal.tax_basis_points;
#endif
    auto runtime_goods = std::make_shared<RuntimeGoods>(actor_registry, goods_setup, product_ids, opening_cash,
        economy::FiscalSetup{tax_basis_points});
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
    if (village) village->install(*runtime_goods);
#endif
    government.runtime_goods = runtime_goods; loan_provider.runtime_goods = runtime_goods;
    for (auto& business : businesses) { business.runtime_goods = runtime_goods; business.stock = 0; }
    for (auto& person : people) { person.runtime_goods = runtime_goods; person.inventory.clear(); }
    market.bindGoods(runtime_goods);
    if (!options.recovery_path.empty()) {
        economy::JournalReader reader(options.recovery_path);
        const auto recovery = runtime_goods->recoverJournal(reader, options.scenario);
        std::cout << "last_committed_day=" << recovery.last_committed_day << '\n';
        std::cout << "incomplete_day=";
        if (recovery.incomplete_day) std::cout << *recovery.incomplete_day;
        else std::cout << "none";
        std::cout << "\npartial_tail=" << (recovery.partial_tail ? "yes" : "no")
                  << "\nrecords=" << recovery.records << '\n';
        return 0;
    }
    if (!options.run_directory.empty()) {
        run_output = std::make_unique<economy::RunOutput>(options.run_directory, options.scenario, options.days);
        std::string source_hash;
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
        if (village) source_hash = village->sourceConfigurationHash();
#endif
        run_output->writeOpening(actor_registry, product_ids, opening_cash, goods_setup, people, businesses,
            tax_basis_points, options.seed.value_or(0), source_hash,
            standard_scenario && options.village_condition.empty() ? "B0" : options.village_condition);
    }
    const bool journal_enabled = !options.journal_path.empty() || run_output;
    if (journal_enabled) {
        const auto journal_path = run_output ? run_output->journalPath() : std::filesystem::path(options.journal_path);
        auto journal = std::make_shared<economy::SettlementJournal>(journal_path);
        runtime_goods->startJournal(std::move(journal), options.scenario);
    }

    std::cout << "=== 中世経済シミュレーション開始 ===\n";
    std::cout << "統合システム: 市場・政府・融資・貿易ルート\n\n";
    
    std::map<std::string, int> basket;
    for (const auto& business : businesses) {
        market.registerProduct(business.product, static_cast<int>(business.price));
        basket[business.product] = 1;
    }
    PriceIndex price_index(market, basket);

    auto total_money = [&]() {
        int64_t total = government.cash() + loan_provider.cash();
        for (const auto& person : people) total += person.cash();
        for (const auto& business : businesses) total += business.cash();
        return total;
    };
    std::cout << "開始時の総資金: " << total_money() << "コイン\n";

    // シミュレーション実行
    const auto runDay = [&](std::uint64_t day) {
#ifndef ECONOMY_LEGACY_CLI_TEST_STUB
        if (village) {
            auto stages = village->prepare(day, *runtime_goods);
            auto pipeline = stages.stages();
            pipeline.funding = [&] { village->fund(day, *runtime_goods, loan_provider); };
            pipeline.distribution = [&] { village->distribute(day, *runtime_goods); };
            const auto completed = simulateDay(people, businesses, market, government, loan_provider, trade_routes,
                                               timeline.get(), std::move(pipeline));
            if (completed) village->close(stages, *runtime_goods, market);
            return completed;
        }
#else
        (void)day;
#endif
        return simulateDay(people, businesses, market, government, loan_provider, trade_routes, timeline.get());
    };
    std::string exit_reason = "finished";
    int status = 0;
    std::signal(SIGINT, requestStop);
    std::signal(SIGTERM, requestStop);
    simulation_started = true;
    for (int day = 1; day <= options.days; ++day) {
        if (stop_signal) {
            exit_reason = "manual stop";
            status = 128 + stop_signal;
            break;
        }
        runtime_goods->beginDay(static_cast<std::uint64_t>(day));
        if (run_output) run_output->started(static_cast<std::uint64_t>(day));
        const auto day_start = timeline ? timeline->beginDay(static_cast<std::uint64_t>(day))
            : economy::GameTime(static_cast<std::uint64_t>(day), 1, 0);
        std::cout << "\n=== Day " << day_start.day << " ===\n";
        if (!runDay(static_cast<std::uint64_t>(day))) {
            std::cerr << "Day " << day << " の処理が完了しなかったため終了します。\n";
            finishAfterFailure("daily processing failed");
            return 1;
        }
        const auto observation = price_index.observe(market);
        if (journal_enabled) {
            economy::CommittedDayData data;
            for (const auto& [label, product] : product_ids) {
                data.reference_prices.emplace(product, economy::Money(market.getPrice(label)));
            }
            for (const auto& person : people) {
                data.next_labor_capacity.emplace(*person.id, economy::Quantity(person.labor_capacity));
                data.satisfaction.emplace(*person.id, person.satisfaction);
            }
            runtime_goods->commitDay(static_cast<std::uint64_t>(day), data);
            if (run_output) {
                run_output->writeCommitted(static_cast<std::uint64_t>(day), actor_registry, *runtime_goods,
                    runtime_goods->ledger().lastCommittedData());
            }
        } else {
            runtime_goods->commitDay(static_cast<std::uint64_t>(day));
        }
        if (csv_writer) csv_writer->writeDay(day, observation, total_money());
        if (timeline) timeline->completeDay(static_cast<std::uint64_t>(day));
        std::cout << "物価指数（基準日=100）: " << observation.value
                  << " | 前日比: " << observation.change_percent << "%\n";
        if (stop_signal) {
            exit_reason = "manual stop";
            status = 128 + stop_signal;
            break;
        }
        const auto& closing = runtime_goods->ledger().lastCommittedData();
        if (options.stop_on_impairment && closing.economy && closing.economy->village_impaired) {
            exit_reason = "economic impairment";
            status = 5;
            break;
        }
    }
    
    if (run_output) {
        run_output->finish(exit_reason);
        std::cout << "保存先: " << run_output->directory().string() << '\n';
    }
    if (status != 0) {
        std::cerr << "exit_reason=" << exit_reason << '\n';
        return status;
    }
    if (options.scenario == "demo" && !journal_enabled) {
        // エージェント間の直接取引の実例
        std::cout << "\n=== エージェント間直接取引 ===\n";
        if (people.size() >= 2) {
            Person& farmer = people[0];
            Person& merchant = people[1];


            std::cout << "取引前 - " << farmer.name << ": " << farmer.cash() << "コイン, "
                     << merchant.name << ": " << merchant.cash() << "コイン\n";

            // 農夫が商人から道具を購入
            bool trade_success = farmer.directTrade(&merchant, "道具", 2, 25);
            if (trade_success) {
                std::cout << "取引成功！\n";
            }

            std::cout << "取引後 - " << farmer.name << ": " << farmer.cash() << "コイン, "
                     << merchant.name << ": " << merchant.cash() << "コイン\n";
        }

        // 融資システムの実例
        std::cout << "\n=== エージェント間融資 ===\n";
        if (people.size() >= 2) {
            Person& borrower = people[0];
            Person& lender = people[1];


            std::cout << "融資前 - 借り手: " << borrower.cash() << "コイン, 貸し手: " << lender.cash() << "コイン\n";

            bool loan_success = borrower.requestLoan(&lender, 100, 5.0f);
            if (loan_success) {
                std::cout << "融資成功！\n";
            }

            std::cout << "融資後 - 借り手: " << borrower.cash() << "コイン, 貸し手: " << lender.cash() << "コイン\n";
        }

        // サービス提供の実例
        std::cout << "\n=== サービス提供 ===\n";
        if (people.size() >= 2) {
            Person& service_provider = people[1];
            Person& client = people[0];


            std::cout << "サービス提供前 - 提供者: " << service_provider.cash()
                     << "コイン, 顧客: " << client.cash() << "コイン\n";

            bool service_success = service_provider.provideService(&client, "相談サービス", 75);
            if (service_success) {
                std::cout << "サービス提供成功！\n";
            }

            std::cout << "サービス提供後 - 提供者: " << service_provider.cash()
                     << "コイン, 顧客: " << client.cash() << "コイン\n";
        }

    }

    // 最終結果表示
    std::cout << "\n=== シミュレーション結果 ===\n";
    for (const auto& person : people) {
        std::cout << person.name << " - 所持金: " << person.cash() 
                 << "コイン, 満足度: " << person.satisfaction << "\n";
    }
    std::cout << "政府最終資金: " << government.cash() << "コイン\n";
    std::cout << "政府最終支持率: " << government.approval_rating << "%\n";
    std::cout << "終了時の総資金: " << total_money() << "コイン\n";
    
    return 0;
    
    } catch (const economy::JournalOutcomeUnknown& e) {
        finishAfterFailure(e.what(), true);
        std::cerr << "ジャーナルの確定結果は未確認です。--recover-journal で照合してください: "
                  << e.what() << '\n';
        return 3;
    } catch (const std::invalid_argument& e) {
        if (!simulation_started) {
            finishAfterFailure("invalid input");
            std::cerr << "exit_reason=invalid input\n" << e.what() << '\n';
            return 2;
        }
        finishAfterFailure(e.what());
        std::cerr << "プログラム実行中に致命的なエラーが発生しました: " << e.what() << "\n";
        return 1;
    } catch (const std::exception& e) {
        finishAfterFailure(e.what());
        std::cerr << "プログラム実行中に致命的なエラーが発生しました: " << e.what() << "\n";
        return 1;
    } catch (...) {
        finishAfterFailure("unknown application error");
        std::cerr << "予期しない致命的エラーが発生しました。\n";
        return 1;
    }
}
