#include "system/simulation.h"
#include <iostream>
#include <set>
#include <limits>

bool simulateDay(std::vector<Person>& people, std::vector<Business>& businesses, Market& market,
                Government& government, LoanProvider& loan_provider, std::vector<TradeRoute>& trade_routes) {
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
            if(person.labor_capacity<0)throw std::invalid_argument("negative previous-day labor capacity");
            if (person.satisfaction < 0 || person.satisfaction > 100) {
                throw std::invalid_argument("NPC satisfaction must be between 0 and 100");
            }
        }
        // Validate every business and aggregate listing before changing any state.
        std::map<std::string, int> offered_stock;
        for (const auto& business : businesses) {
            if (business.product.empty() || business.price <= 0 ||
                business.price > std::numeric_limits<int>::max() ||
                business.daily_production < 0 || business.goodsStock() < 0 ||
                business.goodsStock() > std::numeric_limits<int>::max() - business.daily_production) {
                throw std::invalid_argument("Invalid business product, price, stock or production");
            }
            const int quantity = business.goodsStock() + business.daily_production;
            auto& total = offered_stock[business.product];
            if (total > std::numeric_limits<int>::max() - quantity) {
                throw std::overflow_error("Combined product inventory exceeds market range");
            }
            total += quantity;
        }

        market.beginGoodsDay();
        const auto runtime=people.front().runtime_goods;
        std::map<economy::ActorId,economy::Quantity> capacities;
        for(const auto& person:people)capacities.emplace(*person.id,economy::Quantity(person.labor_capacity));
        if(!runtime->startLaborDay(capacities))throw std::runtime_error("previous-day labor capacity rejected");
        // Pay before production. The same person's total commitments are bounded
        // across all employers, including the business they own.
        for(std::size_t i=0;i<people.size();++i) {
            auto& person=people[i];auto& employer=businesses[i%businesses.size()];
            if(person.daily_income>0)runtime->grantLabor(*employer.id,*person.id,1,person.daily_income,3);
        }
        for(auto& business:businesses) if(business.daily_production>0 && !runtime->availableLabor(*business.id))
            runtime->ownerWork(*business.id,1,3);
        // 生産活動
        for (auto& business : businesses) {
            int production = runtime->availableLabor(*business.id)>0?business.daily_production:0;
            business.produceGoods(production);
            std::cout << business.product << "の生産者が" << production << "個生産しました。在庫: " << business.goodsStock() << "\n";
        }
        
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
    
    // Rebuild each product's listings from the businesses' authoritative inventory.
    std::set<std::string> initialized_products;
    for (auto& business : businesses) {
        if (initialized_products.insert(business.product).second) {
            const int quoted_price = market.getPrice(business.product);
            market.registerProduct(business.product, quoted_price > 0 ? quoted_price : static_cast<int>(business.price));
        }
        market.listOwner(business);
        std::cout << business.product << "が" << business.goodsStock() << "個、"
                  << market.getPrice(business.product) << "コインで市場に出品されました。\n";
    }

    market.captureGoodsSupply();

    // 政府による税収
    std::cout << "\n=== 政府活動 ===\n";
    for (auto& person : people) {
        if (person.cash() > 100) {  // 所持金が100以上の場合のみ課税
            bool tax_collected = government.collectTax(&person);
            if (tax_collected) {
                std::cout << person.name << "から税金を徴収しました。\n";
            }
        }
    }
    
    // 個人の消費活動
    for (size_t person_index = 0; person_index < people.size(); ++person_index) {
        auto& person = people[person_index];
        // 融資の検討（所持金が少ない場合）
        if (person.cash() < 50) {
            bool loan_granted = loan_provider.provideLoan(&person, 100);
            if (loan_granted) {
                std::cout << person.name << "が100コインの融資を受けました。\n";
            }
        }
        
        // One daily intent owns the household's food need and purchase budget.
        // Held food is credited before any shop is searched.
        const auto opened=person.runtime_goods->openFoodIntent(*person.id,1,person.cash(),1);
        if(opened.status!=economy::SettlementStatus::Succeeded || !opened.intent_id)
            throw std::runtime_error("food intent creation rejected");
        // Phase1 keeps wheat preference; bread is an indivisible alternative.
        // Both attempts use the same intent, so replacing an unfilled wheat
        // plan with bread cannot add a second complete food demand.
        for(const auto& food: {std::string("小麦"),std::string("パン")}) {
            if(!person.runtime_goods->isFood(food)) continue;
            if(person.runtime_goods->intent(*opened.intent_id).remainingNeed().value()==0) break;
            if(market.getPrice(food)<=0 || person.cash()<market.getPrice(food)) continue;
            auto seller=std::find_if(businesses.begin(),businesses.end(),[&](const Business& business) {
                return business.product==food && business.goodsStock()>0;
            });
            if(seller==businesses.end()) seller=std::find_if(businesses.begin(),businesses.end(),[&](const Business& business) {
                return business.product==food;
            });
            if(seller!=businesses.end() && market.transact(&person,&*seller,food,1)) {
                const auto paid=person.runtime_goods->lastTradeResult()->amount.value();
                std::cout << person.name << "が" << food << "を" << paid << "コインで購入しました。\n";
            }
        }
        const bool ate_wheat=person.runtime_goods->isFood("小麦") && person.removeInventoryItem("小麦");
        const bool ate_bread=!ate_wheat && person.runtime_goods->isFood("パン") && person.removeInventoryItem("パン");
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
    }
    
    // 政府の政策実施
    if (government.cash() > 500) {
        std::cout << "\n=== 政府政策 ===\n";
        // 補助金政策の例（各業者の业种に基づいて）
        for (auto& business : businesses) {
            if (business.product == "小麦") {
                business.sector = "農業";
            } else if (business.product == "パン") {
                business.sector = "製造業";
            }
            
            // 補助金制度を設定
            government.sector_subsidies[business.sector] = 50.0f;
            bool policy_implemented = government.implementPolicy("subsidy", &business);
            if (policy_implemented) {
                std::cout << business.product << "生産者(" << business.sector << ")に補助金を支給しました。\n";
            }
        }
    }
    
    // After daily living/production cash flows, collect from each contractual
    // borrower only. Final recovery precedes non-cash debt forgiveness.
    people.front().runtime_goods->repayDueLoans();

    people.front().runtime_goods->closeLaborDay();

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
    
    
    if (!people.front().runtime_goods->audit()) throw std::logic_error("daily cash/goods audit failed");
    return true;
    } catch (const std::exception& e) {
        std::cerr << "シミュレーション中に重大なエラーが発生しました: " << e.what() << "\n";
        std::cerr << "シミュレーションを停止します。\n";
        return false;
    } catch (...) {
        std::cerr << "予期しないエラーが発生しました。シミュレーションを停止します。\n";
        return false;
    }
}

