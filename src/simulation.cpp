#include "system/simulation.h"
#include "circulation/employment.h"
#include "circulation/households.h"
#include "circulation/input_procurement.h"
#include "circulation/merchant_handling.h"
#include "circulation/primary_production.h"
#include "circulation/processing.h"
#include <algorithm>
#include <iostream>
#include <numeric>
#include <set>
#include <string_view>
#include <limits>

bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                RuntimeTimeline* timeline) {
    return simulateDay(people, businesses, market, government, loan_provider, trade_routes, timeline, CirculationDayStages{});
}

bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                RuntimeTimeline* timeline, economy::circulation::EmploymentCycle* employment) {
    return simulateDay(people, businesses, market, government, loan_provider, trade_routes, timeline, CirculationDayStages{employment});
}

bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes,
                RuntimeTimeline* timeline, CirculationDayStages circulation) {
    auto* employment = circulation.employment;
    auto* primary = circulation.primary;
    auto* procurement = circulation.procurement;
    auto* processing = circulation.processing;
    auto* restock = circulation.restock;
    auto* households = circulation.households;
    auto* economic = circulation.economic;
    std::cout << "=== 1日の経済活動をシミュレート ===\n";
    
    // 安全性チェック
    if (people.empty() || businesses.empty()) {
        std::cerr << "エラー: エージェントまたは企業が設定されていません。\n";
        return false;
    }
    
    try {
        if (!market.hasGoodsLedger()) throw std::logic_error("simulation requires bound goods ledger");
        std::set<economy::ActorId> runtime_ids;
        for (const auto& person : people) {
            if (!market.usesGoods(person.runtime_goods) || !person.id) throw std::logic_error("unbound household");
            person.runtime_goods->validateActor(*person.id, economy::ActorKind::Person);
            if (!runtime_ids.insert(*person.id).second) throw std::invalid_argument("duplicate runtime actor");
        }
        for (const auto& business : businesses) {
            if (!market.usesGoods(business.runtime_goods) || !business.id) throw std::logic_error("unbound business");
            business.runtime_goods->validateActor(*business.id, economy::ActorKind::Business);
            if (!runtime_ids.insert(*business.id).second) throw std::invalid_argument("duplicate runtime actor");
        }
        const auto validateInstitution = [&](const Agent& agent, economy::ActorKind kind) {
            if (!market.usesGoods(agent.runtime_goods)) throw std::invalid_argument("unbound institution cash");
            if (!agent.id) throw std::invalid_argument("unregistered institution");
            people.front().runtime_goods->validateActor(*agent.id, kind);
            if (!runtime_ids.insert(*agent.id).second) throw std::invalid_argument("duplicate institution actor");
        };
        validateInstitution(government, economy::ActorKind::Government);
        validateInstitution(loan_provider, economy::ActorKind::Lender);
        for (const auto& person : people) {
            if(!households && person.labor_capacity<0)throw std::invalid_argument("negative previous-day labor capacity");
            if (person.satisfaction < 0 || person.satisfaction > 100) {
                throw std::invalid_argument("NPC satisfaction must be between 0 and 100");
            }
        }
        for (const auto& business : businesses) {
            if (business.product.empty() || business.price <= 0 || business.price > std::numeric_limits<int>::max() ||
                (business.working_capital_reserve && *business.working_capital_reserve < 0) || business.goodsStock() < 0) {
                throw std::invalid_argument("invalid business product, price, stock or reserve");
            }
        }

        const auto runtime=people.front().runtime_goods;
        std::vector<std::size_t> person_order(people.size()),business_order(businesses.size());
        std::iota(person_order.begin(),person_order.end(),0);
        std::iota(business_order.begin(),business_order.end(),0);
        std::sort(person_order.begin(),person_order.end(),[&](std::size_t a,std::size_t b){return *people[a].id<*people[b].id;});
        std::sort(business_order.begin(),business_order.end(),[&](std::size_t a,std::size_t b){return *businesses[a].id<*businesses[b].id;});
        const auto day=runtime->currentDay()+1;
        std::map<economy::ActorId, economy::Quantity> capacities;
        for (const auto index : person_order) {
            const auto actor = *people[index].id;
            const auto capacity = households ? households->people.at(actor).needs().labor_capacity :
                economy::Quantity(people[index].labor_capacity);
            capacities.emplace(actor, capacity);
        }
        std::set<economy::ActorId> participating_businesses;
        for (const auto index : business_order) participating_businesses.insert(*businesses[index].id);
        std::optional<std::pair<std::string_view, std::string_view>> authority;
        const auto validateAuthority = [&](const std::string& run, const std::string& config) {
            const auto identity = std::make_pair(std::string_view(run), std::string_view(config));
            if (authority && *authority != identity) throw std::invalid_argument("circulation stages must share a run and configuration");
            authority = identity;
        };
        if (employment) validateAuthority(employment->plan.run_id, employment->plan.config_hash);
        if (primary) validateAuthority(primary->run_id, primary->config_hash);
        if (procurement) validateAuthority(procurement->run_id, procurement->config_hash);
        if (processing) validateAuthority(processing->run_id, processing->config_hash);
        if (restock) validateAuthority(restock->run_id, restock->config_hash);
        if (households) validateAuthority(households->run_id, households->config_hash);
        std::map<economy::ActorId, economy::Quantity> configured_output;
        if (employment) {
            if (employment->finished) throw std::invalid_argument("employment plan has already been used");
            for (const auto& [employer, target] : employment->plan.businesses) {
                if (!participating_businesses.count(employer)) {
                    throw std::invalid_argument("employment target is outside the active simulation fleet");
                }
            }
            runtime->validateEmploymentPlan(employment->plan, day, capacities);
        }
        if (primary) {
            if (primary->day != day || !primary->produced.empty() || !economy::validDecisionId(primary->run_id) ||
                !economy::validHash(primary->config_hash)) {
                throw std::invalid_argument("invalid primary production day or authority");
            }
            for (const auto& [actor, plan] : primary->plans) {
                const auto business = std::find_if(businesses.begin(), businesses.end(),
                    [&](const Business& b) { return b.id == actor; });
                if (actor != plan.business || business == businesses.end() || !runtime->hasPrimaryProduction(actor)) {
                    throw std::invalid_argument("primary production plan is outside the active business fleet");
                }
                configured_output.emplace(actor, runtime->validatePrimaryPlan(plan, day, business->product));
            }
        } else {
            for (const auto& business : businesses) {
                if (runtime->hasPrimaryProduction(*business.id)) {
                    throw std::invalid_argument("configured primary business requires a daily production stage");
                }
            }
        }
        if (procurement) runtime->validateProcurementCycle(*procurement, day, participating_businesses);
        if (processing) {
            if (processing->day != day || !processing->produced.empty() || !economy::validDecisionId(processing->run_id) ||
                !economy::validHash(processing->config_hash)) {
                throw std::invalid_argument("invalid processing day or authority");
            }
            for (const auto& [actor, plan] : processing->plans) {
                const auto business = std::find_if(businesses.begin(), businesses.end(),
                    [&](const Business& b) { return b.id == actor; });
                if (actor != plan.business || business == businesses.end() || !runtime->hasProcessingProduction(actor)) {
                    throw std::invalid_argument("processing plan is outside the active business fleet");
                }
                configured_output.emplace(actor, runtime->validateProcessingPlan(plan, day, business->product));
                if (procurement) {
                    const auto input = procurement->plans.find(actor);
                    if (input != procurement->plans.end() && (input->second.operation.version != plan.version ||
                            !(input->second.operation.planned_batches == plan.planned_batches))) {
                        throw std::invalid_argument("procurement and processing plans must match");
                    }
                }
            }
        } else {
            for (const auto& business : businesses) {
                if (runtime->hasProcessingProduction(*business.id)) {
                    throw std::invalid_argument("configured processing business requires a daily processing stage");
                }
            }
        }
        constexpr auto max_listed = std::numeric_limits<int>::max();
        std::map<std::string, std::int64_t> aggregate;
        for (const auto& business : businesses) {
            const auto output = configured_output.find(*business.id);
            const bool configured = runtime->hasPrimaryProduction(*business.id) || runtime->hasProcessingProduction(*business.id);
            const auto projected = configured ? (output == configured_output.end() ? 0 : output->second.value()) :
                business.daily_production;
            const auto stock = business.goodsStock();
            auto& total = aggregate[business.product];
            if (projected < 0 || stock > max_listed - total || projected > max_listed - total - stock) {
                throw std::overflow_error("combined product stock or configured production exceeds market range");
            }
            total += stock + projected;
        }
        if (restock) runtime->validateMerchantCycle(*restock, day, participating_businesses);
        if (households) runtime->validateHouseholdCycle(*households, day, capacities, participating_businesses);
        if (economic) {
            if (!households) throw std::invalid_argument("economic observations require configured household meals");
            runtime->validateEconomicCycle(*economic, day, participating_businesses);
        }
        const auto enter=[&](DailyPhase phase) {
            if(timeline)timeline->enterPhase(day,static_cast<unsigned int>(phase));
        };

        runtime->beginDecisionDay(day);
        const auto phaseBusinesses = [&](unsigned phase, const auto& plans) {
            std::vector<economy::ActorId> actors;
            for (const auto& [actor, ignored] : plans) actors.push_back(actor);
            return runtime->decisionOrder(phase, std::move(actors));
        };
        const auto phasePeople = [&](unsigned phase, bool rotate_legacy) {
            std::vector<economy::ActorId> actors;
            for (const auto index : person_order) actors.push_back(*people[index].id);
            if (runtime->drivesDecisions()) return runtime->decisionOrder(phase, std::move(actors));
            if (rotate_legacy) std::rotate(actors.begin(), actors.begin() + (day - 1) % actors.size(), actors.end());
            return actors;
        };
        // 1. Day start: advance the shared clock, post daily interest, freeze
        // labor capacities, government plans and business reserves.
        enter(DailyPhase::DayStart);
        market.beginGoodsDay();
        if(!runtime->startLaborDay(capacities))throw std::runtime_error("previous-day labor capacity rejected");
        for(const auto index:business_order)if(businesses[index].working_capital_reserve &&
            !runtime->freezeBusinessFinance(*businesses[index].id,*businesses[index].working_capital_reserve))
            throw std::runtime_error("business finance plan rejected");
        std::vector<Business> ordered_businesses;
        ordered_businesses.reserve(business_order.size());
        for(const auto index:business_order)ordered_businesses.push_back(businesses[index]);
        if (procurement) runtime->openProcurementQuotes(*procurement);
        if (restock) runtime->openWholesaleQuotes(*restock);
        if (households) runtime->openRetailQuotes(*households);
        if(!government.freezeBudget(ordered_businesses))
            throw std::runtime_error("government budget rejected");

        // 2. Funding: the frozen public budget and emergency household loans
        // settle before employment and all purchases.
        enter(DailyPhase::Funding);
        if(!government.spendBudget())throw std::runtime_error("government budget spending rejected");
        if (employment) runtime->completePublicWork();
        if (circulation.funding) {
            circulation.funding();
        } else {
            for(const auto index:person_order) {
                auto& person=people[index];
                if(person.cash()<50 && loan_provider.provideLoan(&person,100,2))
                    std::cout << person.name << "が100コインの融資を受けました。\n";
            }
        }

        // 3. Employment: wages and the matching labor slots commit together.
        enter(DailyPhase::Employment);
        std::map<economy::ActorId, economy::circulation::OpenJobs> postings;
        if (employment) {
            postings = runtime->runEmploymentPhase(employment->plan, capacities);
        } else {
            // Pay before production. The same person's total commitments are bounded
            // across all employers, including the business they own.
            for(std::size_t position=0;position<person_order.size();++position) {
                auto& person=people[person_order[position]];
                auto& employer=businesses[business_order[position%business_order.size()]];
                if(person.daily_income>0)runtime->grantLabor(*employer.id,*person.id,1,person.daily_income,3);
            }
            for(const auto index:business_order) {auto& business=businesses[index];if(business.daily_production>0 && !runtime->availableLabor(*business.id))
                runtime->ownerWork(*business.id,1,3);
            }
        }

        // 4. Primary production.
        enter(DailyPhase::PrimaryProduction);
        std::map<economy::ActorId, economy::PrimaryProductionPlan> produced_primary;
        if (primary && runtime->drivesDecisions()) {
            for (const auto actor : phaseBusinesses(4, primary->plans)) {
                produced_primary.emplace(actor, runtime->producePlannedPrimary(primary->plans.at(actor),
                    primary->run_id, primary->config_hash));
            }
        }
        for (const auto index : business_order) {
            auto& business = businesses[index];
            std::int64_t production = 0;
            if (primary && runtime->hasPrimaryProduction(*business.id)) {
                const auto plan = primary->plans.find(*business.id);
                if (plan != primary->plans.end()) {
                    if (!runtime->drivesDecisions()) {
                        produced_primary.emplace(*business.id,
                            runtime->producePlannedPrimary(plan->second, primary->run_id, primary->config_hash));
                    }
                    production = produced_primary.at(*business.id).output.value();
                }
            } else if (!runtime->hasProcessingProduction(*business.id)) {
                production = runtime->availableLabor(*business.id) > 0 ? business.daily_production : 0;
                business.produceGoods(static_cast<int>(production), 4);
            }
            std::cout << business.product << "の生産者が" << production << "個生産しました。在庫: " << business.goodsStock() << "\n";
        }

        // 5. Raw-material movement. The phase boundary is explicit even when
        // the current scenario has no configured shipment.
        enter(DailyPhase::RawMaterials);
        std::map<economy::ActorId, economy::circulation::ProcurementResult> acquired;
        if (procurement) {
            std::map<economy::QuoteId, economy::circulation::PrimaryInputSupplyRow*> observed_quotes;
            if (procurement->supply_observation) {
                auto& observation = *procurement->supply_observation;
                observation.procurement_completed = false;
                for (auto& row : observation.sellers) {
                    const auto produced = produced_primary.find(row.seller);
                    row.actual_output = produced == produced_primary.end() ? economy::Quantity(0) : produced->second.output;
                    row.sold = economy::Quantity(0);
                    row.available_before_procurement = runtime->ledger().saleableQuantity(row.seller, row.product);
                    const auto quote = runtime->ledger().findQuote(
                        row.seller, row.product, day, economy::TradeChannel::ProducerInput);
                    if (quote) observed_quotes.emplace(quote->id, &row);
                }
            }
            for (const auto actor : phaseBusinesses(5, procurement->plans)) {
                acquired.emplace(actor, runtime->procureInputs(*procurement, procurement->plans.at(actor)));
            }
            if (procurement->supply_observation) {
                for (const auto& trade : runtime->ledger().recentTrades(day)) {
                    if (trade.time.day != day || trade.time.phase != 5) continue;
                    const auto row = observed_quotes.find(trade.quote_id);
                    if (row != observed_quotes.end()) row->second->sold = row->second->sold.add(trade.quantity);
                }
                procurement->supply_observation->procurement_completed = true;
            }
        } else {
            // 貿易ルートによる商品移動
            for (auto& route : trade_routes) {
                if (route.travel_time > 0 && !route.goods.empty()) {
                    std::cout << "=== 貿易ルート活動 ===\n";
                    std::cout << "拠点" << route.from_location_id << " から 拠点" << route.to_location_id << " への貿易が実行されました\n";
                    std::cout << "輸送品目: ";
                    for (const auto& item : route.goods) {
                        if (item.second > 0) {
                            std::cout << item.first << "(" << item.second << "個) ";
                        }
                    }
                    std::cout << " (移動時間: " << route.travel_time << "日)\n";
                }
            }
        }

        // 6. Processing. Recipes are executed by configured scenario rules;
        // the sample scenarios have no processing recipe yet.
        enter(DailyPhase::Processing);
        std::map<economy::ActorId, economy::DatedProductionPlan> produced_processing;
        if (processing) {
            for (const auto actor : phaseBusinesses(6, processing->plans)) {
                produced_processing.emplace(actor, runtime->producePlannedProcessing(processing->plans.at(actor),
                    processing->run_id, processing->config_hash));
            }
        }

        // 7. Merchant restock: rebuild listings from authoritative inventory.
        enter(DailyPhase::MerchantRestock);
        std::set<std::string> initialized_products;
        for (const auto index:business_order) {auto& business=businesses[index];
        if (initialized_products.insert(business.product).second) {
            const int quoted_price = market.getPrice(business.product);
            market.registerProduct(business.product, quoted_price > 0 ? quoted_price : static_cast<int>(business.price));
        }
        market.listOwner(business);
        std::cout << business.product << "が" << business.goodsStock() << "個、"
                  << market.getPrice(business.product) << "コインで市場に出品されました。\n";
    }

    std::map<economy::ActorId, economy::circulation::MerchantRestockResult> restocked;
    if (restock) {
        for (const auto actor : phaseBusinesses(7, restock->merchants)) {
            restocked.emplace(actor, runtime->restockMerchant(*restock, actor, market));
        }
    }

    market.captureGoodsSupply();

    // 8. Household purchases. Distributions occur later and cannot fund these.
    enter(DailyPhase::HouseholdPurchases);
    std::map<economy::ActorId, economy::circulation::FoodPurchases> purchased_food;
    if (households) {
        std::optional<std::set<economy::ActorId>> idle_sellers;
        if (economic) {
            idle_sellers.emplace();
            for (const auto& [actor, input] : economic->businesses) {
                if (input.previous.status == economy::OperatingStatus::Idle) idle_sellers->insert(actor);
            }
        }
        for (const auto actor : phasePeople(8, true)) {
            purchased_food.emplace(actor, runtime->buyHouseholdFood(*households, actor, idle_sellers));
        }
    } else {
        for (const auto person_index:person_order) {
            auto& person = people[person_index];
            // One daily intent owns the household's food need and purchase budget.
            // Held food is credited before any shop is searched.
            const auto opened=person.runtime_goods->openFoodIntent(*person.id,1,person.cash(),1,8);
            if(opened.status!=economy::SettlementStatus::Succeeded || !opened.intent_id)
                throw std::runtime_error("food intent creation rejected");
            // Phase1 keeps wheat preference; bread is an indivisible alternative.
            // Both attempts use the same intent, so replacing an unfilled wheat
            // plan with bread cannot add a second complete food demand.
            for(const auto& food: {std::string("小麦"),std::string("パン")}) {
                if(!person.runtime_goods->isFood(food)) continue;
                if(person.runtime_goods->intent(*opened.intent_id).remainingNeed().value()==0) break;
                if(market.getPrice(food)<=0 || person.cash()<market.getPrice(food)) continue;
                Business* seller=nullptr;
                for(const auto index:business_order)if(businesses[index].product==food && businesses[index].goodsStock()>0){seller=&businesses[index];break;}
                if(!seller)for(const auto index:business_order)if(businesses[index].product==food){seller=&businesses[index];break;}
                if(seller && market.transact(&person,seller,food,1,8)) {
                    const auto paid=person.runtime_goods->lastTradeResult()->amount.value();
                    std::cout << person.name << "が" << food << "を" << paid << "コインで購入しました。\n";
                }
            }
        }
    }

    // 9. Meals: today's result determines the capacity offered at the start of
    // the next day; it cannot retroactively change today's labor.
    enter(DailyPhase::Meals);
    std::map<economy::ActorId, economy::circulation::CompletedLifeDay> meals;
    if (households) {
        for (const auto actor : phasePeople(9, false)) {
            meals.emplace(actor, runtime->eatHouseholdMeal(*households, actor));
        }
    } else {
        for(const auto person_index:person_order) {
            auto& person=people[person_index];
            const bool ate_wheat=person.runtime_goods->isFood("小麦") && person.removeInventoryItem("小麦",9);
            const bool ate_bread=!ate_wheat && person.runtime_goods->isFood("パン") && person.removeInventoryItem("パン",9);
            // 満足度の更新（簡易版）
            if (ate_wheat || ate_bread) {
                int satisfaction_increase = 10;
                person.setSatisfaction(std::min(100, person.satisfaction + satisfaction_increase));
                std::cout << person.name << "の満足度が" << satisfaction_increase << "ポイント上昇し、"
                         << person.satisfaction << "になりました。\n";
            } else {
                int satisfaction_decrease = 5;
                person.setSatisfaction(std::max(0, person.satisfaction - satisfaction_decrease));
                std::cout << person.name << "の満足度が" << satisfaction_decrease << "ポイント低下し、"
                         << person.satisfaction << "になりました。\n";
            }
            person.labor_capacity=(ate_wheat || ate_bread)?1:0;
        }
    }

    // 10. Repayment follows all living and operating expenditure.
    enter(DailyPhase::Repayment);
    // After daily living/production cash flows, collect from each contractual
    // borrower only. Final recovery precedes non-cash debt forgiveness.
    runtime->repayDueLoans();

    // 11. Distributions use the post-repayment cash, profit and reserve limit.
    enter(DailyPhase::Distribution);
    if (circulation.distribution) {
        circulation.distribution();
    } else {
        for(const auto index:business_order) {
            auto& business=businesses[index];
            const auto limit=runtime->distributionLimit(*business.id).value();
            if(limit>0 && !business.distributeProfit(limit))
                throw std::runtime_error("profit distribution rejected");
        }
    }

    // 12. Close unused labor and derive tomorrow's prices once.
    enter(DailyPhase::DayEnd);
    runtime->closeLaborDay();

    // 日末に需給を集計し、翌日の価格を決定
    market.clearDaily();

    // 市場の状況を表示
    std::cout << "\n=== 市場の状況 ===\n";
    for (const auto& product : {"小麦", "パン", "道具"}) {
        try {
            std::cout << product << ": " << market.getStock(product) << "個 (価格: " 
                     << market.getPrice(product) << "コイン)\n";
        } catch (const std::invalid_argument&) {
            // 商品が存在しない場合はスキップ
            continue;
        }
    }
    
    std::cout << "政府の資金: " << government.cash() << "コイン\n";
    std::cout << "政府の支持率: " << government.approval_rating << "%\n";
    
    
    if (!runtime->audit()) throw std::logic_error("daily cash/goods audit failed");
    if (employment) employment->finished = runtime->summarizeEmployment(employment->plan, capacities, postings);
    if (primary) primary->produced = std::move(produced_primary);
    if (procurement) procurement->results = std::move(acquired);
    if (processing) processing->produced = std::move(produced_processing);
    if (restock) restock->results = std::move(restocked);
    if (economic) {
        auto result = runtime->observeEconomyDay(*economic, purchased_food, meals, *households,
            procurement ? &procurement->results : nullptr);
        runtime->recordEconomicDay(result);
        economic->result = std::move(result);
    }
    if (households) {
        runtime->recordHouseholdDay(meals);
        for (auto& person : people) {
            const auto& result = meals.at(*person.id).record;
            person.labor_capacity = result.capacity_next_day.value();
            person.setSatisfaction(result.fulfilled.value() ? std::min(100, person.satisfaction + 10) :
                                                             std::max(0, person.satisfaction - 5));
        }
        households->purchases = std::move(purchased_food);
        households->meals = std::move(meals);
    }
    return true;
    } catch (const economy::JournalOutcomeUnknown&) {
        throw;
    } catch (const std::exception& e) {
        std::cerr << "シミュレーション中に重大なエラーが発生しました: " << e.what() << "\n";
        std::cerr << "シミュレーションを停止します。\n";
        return false;
    } catch (...) {
        std::cerr << "予期しないエラーが発生しました。シミュレーションを停止します。\n";
        return false;
    }
}

