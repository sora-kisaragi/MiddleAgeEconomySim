#include "circulation/configured_village.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

namespace economy::circulation {
namespace {

constexpr const char* run_id = "village-fixture";
constexpr std::size_t order_limit = 16;
const MerchantPreferenceRanges preferences{{1, 2}, {500, 1400}, {400, 2200}};

std::string labelFor(const FourPersonFixture& fixture, ProductId product) {
    const auto result = std::find_if(fixture.product_labels.begin(), fixture.product_labels.end(),
        [&](const auto& item) { return item.second == product; });
    if (result == fixture.product_labels.end()) throw std::logic_error("village product not in catalog");
    return result->first;
}

std::vector<DemandDay> purchaseHistory(const RuntimeGoods& goods, ActorId seller, ProductId product,
                                        std::uint64_t closing_day) {
    std::vector<DemandDay> days;
    const auto trades = goods.trades();
    const auto history = goods.orderHistory();
    const auto first_day = closing_day > 7 ? closing_day - 6 : 1;
    for (std::uint64_t day = first_day; day <= closing_day; ++day) {
        std::map<IntentId, DemandOutcome> figures;
        for (const auto& trade : trades) {
            if (trade.time.day == day && trade.seller == seller && trade.product == product && trade.intent_id) {
                const auto intent = *trade.intent_id;
                auto& row = figures.try_emplace(intent, DemandOutcome{intent, 1, Quantity(0), Quantity(0)}).first->second;
                row.sold = row.sold.add(trade.quantity);
            }
        }
        std::map<QuoteId, Quote> locations;
        for (const auto& quote : goods.ledger().publicQuotes(day)) {
            if (quote.seller == seller && quote.product == product) locations.emplace(quote.id, quote);
        }
        std::set<IntentId> seen;
        for (auto at = history.rbegin(); at != history.rend(); ++at) {
            const auto& event = at->event;
            if (event.time.day < day) break;
            if (event.time.day != day ||
                (event.state != PurchaseOrderState::Filled && event.state != PurchaseOrderState::PartiallyFilled &&
                 event.state != PurchaseOrderState::Rejected) || !seen.insert(event.intent_id).second) continue;
            if (at->reason != SettlementReason::InsufficientGoods &&
                !(at->reason == SettlementReason::None && event.state == PurchaseOrderState::PartiallyFilled)) continue;
            const auto order = goods.ledger().order(event.order_id);
            if (!locations.count(order.quote_id) || !order.planned_quantity.value()) continue;
            auto& row = figures.try_emplace(event.intent_id,
                DemandOutcome{event.intent_id, event.revision, Quantity(0), Quantity(0)}).first->second;
            row.revision = event.revision;
            row.affordable_unfilled = order.planned_quantity;
        }
        DemandDay row{day, {}};
        for (const auto& [intent, outcome] : figures) row.outcomes.push_back(outcome);
        days.push_back(std::move(row));
    }
    return days;
}

DecisionDraft draftFor(RuntimeGoods& goods, const std::string& config, ActorId actor, unsigned phase,
                       std::string slot, ObservationParameters params) {
    const auto time = goods.nextDecisionTime(phase);
    const auto id = "d" + std::to_string(time.day) + ".p" + std::to_string(phase) + ".a" +
        std::to_string(actor.value()) + "." + slot;
    return {run_id, id, actor, time, std::move(slot), {config, "traits.v1", "village.v1", "rule.v1"},
        std::move(params), {{"pass", PassAction{"keep-existing"}}}};
}

DecisionExecution choosePlan(RuntimeGoods& goods, const DecisionRequest& request, ReasonCode reason) {
    const auto& pick = request.candidates().back();
    return goods.choose(request, DecisionResponse{"decision.v1", request.decisionId(), request.inputHash(),
        pick.id, std::holds_alternative<PassAction>(pick.action) ? ReasonCode::NoAction : reason});
}

} // namespace

ConfiguredVillage::ConfiguredVillage(Money household_opening_cash, Money enterprise_opening_cash, VillageExercise exercise)
    : fixture_(fourPersonFixture()), exercise_(exercise) {
    if (exercise < VillageExercise::FreeMarket || exercise > VillageExercise::WheatShock) {
        throw std::invalid_argument("unknown configured village exercise");
    }
    for (const auto& [id, life] : fixture_.settings.values().life) {
        people_.emplace(id, LifeState::fromSettings(fixture_.settings, id));
        fixture_.opening_cash.insert_or_assign(fixture_.registry.accountFor(id).id, household_opening_cash);
    }
    for (const auto key : {"farm", "forest", "bakery", "merchant"}) {
        fixture_.opening_cash.insert_or_assign(fixture_.registry.accountFor(actor(key)).id, enterprise_opening_cash);
    }
    fixture_.cash_total = Money(0);
    for (const auto& [account, cash] : fixture_.opening_cash) fixture_.cash_total = fixture_.cash_total.add(cash);
    for (const auto& [key, quote] : fixture_.quotes) prices_.emplace(key, quote.price);
    const auto manifest = fixtureManifest(fixture_) + "exercise " + std::to_string(static_cast<unsigned>(exercise_)) + "\n";
    const auto digest = sha256(std::vector<std::uint8_t>(manifest.begin(), manifest.end()));
    constexpr char digits[] = "0123456789abcdef";
    for (const auto byte : digest) {
        config_hash_.push_back(digits[byte >> 4]);
        config_hash_.push_back(digits[byte & 15]);
    }
    for (const auto key : {"farm", "forest", "bakery", "merchant"}) {
        const auto id = actor(key);
        operations_.emplace(id, OperatingDayState{id, 0, OperatingStatus::Active, OperatingReason::Plan,
            Quantity(0), Quantity(0), 0, 0, {}});
    }
}

GoodsSetup ConfiguredVillage::goodsSetup() const {
    auto goods = fixture_.goodsSetup();
    goods.primary_production = primaryProductionRules(fixture_.settings);
    goods.processing_production = processingProductionRules(fixture_.settings);
    goods.merchant_units_per_labor = merchantHandlingRules(fixture_.settings);
    goods.require_village_checkpoints = true;
    return goods;
}

void ConfiguredVillage::initialize(std::vector<Person>& people, std::vector<Business>& businesses,
    Government& government, LoanProvider& lender, Market& market) const {
    const auto money = [&](ActorId id) { return fixture_.opening_cash.at(fixture_.registry.accountFor(id).id).value(); };
    people.clear();
    for (const auto& [id, life] : people_) {
        Person person;
        person.id = id;
        person.name = fixture_.registry.actor(id).name;
        person.setOpeningCash(money(id));
        person.labor_capacity = life.needs().labor_capacity.value();
        people.push_back(std::move(person));
    }
    const auto& config = fixture_.settings.values();
    const std::map<ProductId, int> prices{{config.products.wheat, 2}, {config.products.wood, 1},
        {config.products.bread, 8}, {config.products.tools, 10}};
    for (const auto& [product, price] : prices) market.registerProduct(labelFor(fixture_, product), price);
    businesses.clear();
    for (const auto key : {"farm", "forest", "bakery", "merchant"}) {
        const auto id = actor(key);
        const auto producer = config.producers.find(id);
        const auto product = producer == config.producers.end() ? config.products.bread
            : config.recipes.at(producer->second.recipe).output;
        Business business;
        business.id = id;
        business.product = labelFor(fixture_, product);
        business.price = prices.at(product);
        business.setOpeningCash(money(id));
        businesses.push_back(std::move(business));
    }
    government.id = actor("government");
    government.setOpeningCash(money(*government.id));
    government.tax_rate = static_cast<int>(fixture_.fiscal.tax_basis_points / 100);
    lender.id = actor("lender");
    lender.setOpeningCash(money(*lender.id));
}

void ConfiguredVillage::install(RuntimeGoods& goods) const {
    goods.enableDecisions(run_id, config_hash_);
}

Quantity ConfiguredVillage::wheatCapacity(std::uint64_t day) const {
    const auto batches = fixture_.settings.values().producers.at(actor("farm")).max_daily_batches;
    return Quantity(exercise_ == VillageExercise::WheatShock && day >= 31 && day <= 60 ? batches / 2 : batches);
}

std::map<ActorId, BusinessPlan> ConfiguredVillage::plan(std::uint64_t day, const RuntimeGoods& goods) const {
    const auto& config = fixture_.settings.values();
    std::vector<MaterialOffer> expected_inputs;
    std::uint64_t quote_id = 0;
    for (const auto& [key, setup] : fixture_.quotes) {
        if (setup.channel != TradeChannel::ProducerInput) continue;
        const auto& seller = config.producers.at(setup.seller);
        const auto& recipe = config.recipes.at(seller.recipe);
        const auto batches = setup.seller == actor("farm") ? wheatCapacity(day) : Quantity(seller.max_daily_batches);
        const auto forecast = batches.multiply(recipe.units_per_batch);
        expected_inputs.push_back({Quote{QuoteId(++quote_id), setup.seller, setup.product,
            prices_.at(key), day, day, setup.channel, setup.store}, forecast});
    }
    std::map<ActorId, BusinessPlan> plans;
    for (const auto& [actor_id, producer] : config.producers) {
        const auto& recipe = config.recipes.at(producer.recipe);
        const auto& ledger = goods.ledger();
        PlanningFacts facts{actor_id, day, day, Money(goods.cash(actor_id)),
            ledger.saleableQuantity(actor_id, recipe.output),
            Quantity(checkedMultiply(producer.max_daily_batches, recipe.units_per_batch)),
            purchaseHistory(goods, actor_id, recipe.output, day - 1), {}, {}, expected_inputs};
        for (const auto& [product, units] : recipe.inputs) {
            const auto held = ledger.goodsBalance(actor_id, product);
            facts.owned_material.emplace(product, held);
            const auto book = ledger.inventoryBookValue(actor_id, product).value();
            facts.owned_unit_estimate.emplace(product, Money(held.value() ? book / held.value() : 0));
        }
        facts.initial_unit_estimate = Money(2);
        if (actor_id == actor("farm")) facts.maximum_batches = wheatCapacity(day);
        facts.reserve_ceiling = Money(5);
        plans.emplace(actor_id, planProduction(fixture_.settings, facts));
    }
    return plans;
}

MerchantProductFacts ConfiguredVillage::merchantFacts(std::uint64_t day, const RuntimeGoods& goods) const {
    const auto merchant = actor("merchant");
    const auto bread = fixture_.settings.values().products.bread;
    const auto fixed = exercise_ == VillageExercise::FreeMarket ? std::optional<Money>{} : std::optional<Money>{Money(8)};
    return {bread, Quantity(4), purchaseHistory(goods, merchant, bread, day - 1),
        goods.ledger().saleableQuantity(merchant, bread), goods.ledger().inventoryBookValue(merchant, bread),
        {}, Money(5), {prices_.at("bread-retail"), Money(5), Money(20), fixed, 500, 1000, 250, 700}};
}

VillageDay ConfiguredVillage::prepare(std::uint64_t day, const RuntimeGoods& goods) const {
    const auto& settings = fixture_.settings;
    VillageDay result{
        {{day, run_id, config_hash_, {0, 1500}, order_limit, {}, {}}, {}},
        {day, run_id, config_hash_, {}},
        {day, run_id, config_hash_, settings, order_limit, {}, {}},
        {day, run_id, config_hash_, {}},
        {day, run_id, config_hash_, preferences, order_limit, {}, {}},
        {day, run_id, config_hash_, settings, Money(0), 64, order_limit, {}, people_},
        {day, {}, village_, {}}};
    const auto plans = next_plans_.empty() ? plan(day, goods) : next_plans_;
    for (const auto& [actor_id, plan_for_business] : plans) {
        if (plan_for_business.day != day) throw std::logic_error("prepared operating plan belongs to another day");
        const auto& recipe = settings.values().recipes.at(plan_for_business.recipe);
        result.employment.plan.businesses.emplace(actor_id, employmentTarget(settings, plan_for_business));
        result.economic.businesses.emplace(actor_id, OperationAssessment{operations_.at(actor_id),
            plan_for_business.target_batches.multiply(recipe.units_per_batch)});
        if (recipe.inputs.empty()) {
            result.primary.plans.emplace(actor_id, plan_for_business);
        } else {
            result.procurement.plans.emplace(actor_id, ProcurementPlan{plan_for_business});
            result.processing.plans.emplace(actor_id, plan_for_business);
        }
    }
    for (const auto& [actor_id, life] : people_) result.employment.plan.looking_for_work.insert(actor_id);
    if (exercise_ != VillageExercise::FreeMarket) {
        result.employment.plan.allowed_employers = {
            {actor("p0"), {actor("forest")}}, {actor("p1"), {actor("farm")}},
            {actor("p2"), {actor("merchant")}}, {actor("p3"), {actor("bakery")}}};
    }
    const auto merchant = actor("merchant");
    const auto& seller = settings.values().merchants.at(merchant);
    const auto jobs = next_shop_ ? next_shop_->labor_slots : Quantity(2);
    const auto wage_limit = next_shop_ ? next_shop_->wage_budget : Money(seller.wage_per_slot).multiply(seller.max_slots);
    result.employment.plan.businesses.emplace(merchant, EmploymentTarget{jobs, Quantity(0),
        Quantity(seller.max_slots), Money(seller.wage_per_slot), wage_limit});
    MerchantDailyPlan restocking{{merchantFacts(day, goods)}, next_shop_ ? next_shop_->reserve : Money(5), Money(0)};
    if (next_shop_) {
        restocking.confirmed_target.emplace(next_shop_->product, next_shop_->target_stock);
        restocking.confirmed_stock_budget = next_shop_->stock_budget;
    }
    result.restock.merchants.emplace(merchant, std::move(restocking));
    result.economic.businesses.emplace(merchant, OperationAssessment{operations_.at(merchant), Quantity(4)});
    for (const auto& [key, setup] : fixture_.quotes) {
        switch (setup.channel) {
            case TradeChannel::ProducerInput:
                result.procurement.quotes.push_back({setup.seller, setup.product, prices_.at(key), day});
                break;
            case TradeChannel::Wholesale:
                result.restock.wholesale.push_back({setup.seller, setup.product, prices_.at(key), day});
                break;
            case TradeChannel::Retail:
                result.households.retail.push_back({setup.seller, setup.product, prices_.at(key), day});
                break;
        }
    }
    return result;
}

void ConfiguredVillage::fund(std::uint64_t day, RuntimeGoods& goods, const LoanProvider& lender) const {
    std::vector<ActorId> residents;
    for (const auto& [person, life] : people_) residents.push_back(person);
    const auto forecast = plan(day, goods);
    const auto food_cost = [&](ActorId person) {
        const auto& config = fixture_.settings.values();
        const auto value = Quantity(config.food_units.at(config.products.bread));
        return prices_.at("bread-retail").multiply(foodQuantityCeiling(people_.at(person).needs().food_required, value));
    };
    for (const auto person : goods.decisionOrder(2, residents)) {
        const auto& owner = fixture_.registry.actor(person);
        auto params = ObservationParameters{};
        params.purpose = "working-capital";
        params.life_capacity = people_.at(person).needs().labor_capacity;
        auto draft = draftFor(goods, config_hash_, person, 2, "owner-funding", std::move(params));
        for (const auto& [business, projected] : forecast) {
            if (fixture_.registry.actor(business).owner_person_id != person) continue;
            const auto& config = fixture_.settings.values();
            const auto& producer = config.producers.at(business);
            const auto& recipe = config.recipes.at(producer.recipe);
            const auto wages = Money(producer.wage_per_slot).multiply(
                checkedMultiply(projected.target_batches.value(), recipe.labor_without_tool));
            const auto budget = wages.add(projected.budget.materials);
            const Money gap(std::max<std::int64_t>(0, budget.value() - goods.cash(business)));
            const auto proposal = planContribution(person, business, Money(goods.cash(person)), food_cost(person), gap,
                {0, 2500}, *owner.personality);
            if (proposal) draft.candidates.push_back({"contribute", *proposal});
            break;
        }
        const auto selected = choosePlan(goods, makeDecisionRequest(fixture_.registry, goods.ledger(), std::move(draft)),
            ReasonCode::FinanceGap);
        if (selected.receipt.status != ReceiptStatus::Applied && selected.receipt.status != ReceiptStatus::Passed) {
            throw std::logic_error("owner contribution failed to settle");
        }
    }

    const auto recent = day > 7 ? day - 7 : 1;
    const auto income = goods.incomeHistory();
    const auto trades = goods.trades();
    for (const auto person : goods.decisionOrder(2, std::move(residents))) {
        RecurringNetFlow flow{Money(0), Money(0), std::min<std::uint64_t>(7, day - 1), Money(0)};
        for (const auto& row : income) {
            if (row.time.day >= recent && row.time.day < day && row.recipient == person && row.kind == IncomeKind::Wage) {
                flow.regular_receipts = flow.regular_receipts.add(row.gross.subtract(row.tax));
            }
        }
        for (const auto& row : trades) {
            if (row.time.day >= recent && row.time.day < day && row.buyer == person && row.time.phase == 8) {
                flow.necessary_expenses = flow.necessary_expenses.add(row.amount);
            }
        }
        ObservationParameters params;
        params.purpose = "food-reserve";
        params.life_capacity = people_.at(person).needs().labor_capacity;
        params.constraints.eligible_for_loan = true;
        params.public_loans.push_back({LoanOfferId(1), *lender.id, Money(100), lender.contract_rate_basis_points,
            day, 1, lender.grace_days});
        const auto request = makeBorrowingRequest(fixture_.registry, goods.ledger(),
            draftFor(goods, config_hash_, person, 2, "food-loan", std::move(params)), food_cost(person), Money(0),
            flow, {Money(100), {1000, 5000}, 4000});
        const auto selected = choosePlan(goods, request, ReasonCode::FinanceGap);
        if (selected.receipt.status != ReceiptStatus::Applied && selected.receipt.status != ReceiptStatus::Passed) {
            throw std::logic_error("configured loan did not settle");
        }
    }
}

void ConfiguredVillage::distribute(std::uint64_t day, RuntimeGoods& goods) const {
    const auto forecast = plan(day + 1, goods);
    for (const auto& [producer, tomorrow] : forecast) {
        const auto reserve = operatingReserve(tomorrow, Money(goods.cash(producer)));
        if (!goods.freezeBusinessFinance(producer, reserve.value(), 11)) {
            throw std::logic_error("producer working reserve could not be frozen");
        }
    }
    const auto merchant = actor("merchant");
    const auto& rule = fixture_.settings.values().merchants.at(merchant);
    const auto wages = Money(rule.wage_per_slot).multiply(rule.max_slots);
    const auto stock = prices_.at("bread-wholesale").multiply(4);
    if (!goods.freezeBusinessFinance(merchant, std::min(goods.cash(merchant), wages.add(stock).value()), 11)) {
        throw std::logic_error("merchant working reserve could not be frozen");
    }

    std::vector<ActorId> businesses{merchant};
    for (const auto& [producer, tomorrow] : forecast) businesses.push_back(producer);
    for (const auto business : goods.decisionOrder(11, std::move(businesses))) {
        const auto owner = *fixture_.registry.actor(business).owner_person_id;
        const auto cap = Money(goods.distributionLimit(business).value());
        const auto reserve = goods.workingReserve(business);
        const auto action = planDistribution(owner, Money(goods.cash(business)), cap, reserve, reserve,
            {0, 0}, *fixture_.registry.actor(owner).personality);
        ObservationParameters params;
        params.purpose = "profit-distribution";
        auto draft = draftFor(goods, config_hash_, business, 11, "profit-distribution", std::move(params));
        if (action) draft.candidates.push_back({"pay", *action});
        const auto selected = choosePlan(goods, makeDecisionRequest(fixture_.registry, goods.ledger(), std::move(draft)),
            ReasonCode::CashReserve);
        if (selected.receipt.status != ReceiptStatus::Applied && selected.receipt.status != ReceiptStatus::Passed) {
            throw std::logic_error("configured distribution did not settle");
        }
    }
}

void ConfiguredVillage::close(VillageDay& day, RuntimeGoods& goods, Market& market) {
    const auto today = day.households.day;
    const auto merchant = actor("merchant");
    const auto decideTomorrow = [&](ActorId actor_id, std::string slot, ObservationParameters parameters, Candidate candidate,
                                    ReasonCode reason) {
        const auto time = goods.nextDecisionTime(12);
        const auto id = "d" + std::to_string(today) + ".p12.a" + std::to_string(actor_id.value()) + "." + slot;
        const auto request = makeDecisionRequest(fixture_.registry, goods.ledger(),
            {run_id, id, actor_id, time, slot, {config_hash_, "traits.v1", "village.v1", "rule.v1"},
                std::move(parameters), {{"pass", PassAction{"keep-existing"}}, std::move(candidate)}});
        const auto selected = goods.choose(request, DecisionResponse{"decision.v1", request.decisionId(), request.inputHash(),
            request.candidates().back().id, reason});
        if (selected.receipt.status != ReceiptStatus::Prepared) {
            throw std::logic_error("tomorrow decision was not prepared");
        }
    };

    const auto facts = merchantFacts(today + 1, goods);
    const auto& seller = fixture_.registry.actor(merchant);
    const auto& owner = fixture_.registry.actor(*seller.owner_person_id);
    const auto price = planMerchantNextPrice(today, facts, preferences, *owner.personality);
    std::map<ActorId, std::vector<std::string>> price_owners;
    for (const auto& [key, listing] : fixture_.quotes) price_owners[listing.seller].push_back(key);
    std::vector<ActorId> sellers;
    for (const auto& [seller_id, keys] : price_owners) sellers.push_back(seller_id);
    auto next_prices = prices_;
    for (const auto seller_id : goods.decisionOrder(12, std::move(sellers))) {
        for (const auto& key : price_owners.at(seller_id)) {
            const auto& listing = fixture_.quotes.at(key);
            const auto proposed = listing.channel == TradeChannel::Retail ? price :
                SetNextPriceAction{listing.product, listing.channel, prices_.at(key), today + 1};
            const auto bound = listing.channel == TradeChannel::Retail
                ? std::make_pair(facts.price.minimum, facts.price.maximum)
                : std::make_pair(proposed.unit_price, proposed.unit_price);
            ObservationParameters price_parameters;
            price_parameters.purpose = "tomorrow-price";
            price_parameters.constraints.channels = {listing.channel};
            price_parameters.constraints.price_bounds.emplace(proposed.product, bound);
            decideTomorrow(seller_id, "tomorrow-price." + key, std::move(price_parameters),
                {"publish", proposed}, ReasonCode::PriceTarget);
            next_prices.insert_or_assign(key, proposed.unit_price);
        }
    }
    prices_.swap(next_prices);

    next_plans_ = plan(today + 1, goods);
    std::vector<ActorId> producers;
    for (const auto& [producer, next] : next_plans_) producers.push_back(producer);
    const auto& terms = fixture_.settings.values().merchants.at(merchant);
    const auto closing_cash = Money(goods.cash(merchant));
    const Money reserve(std::min<std::int64_t>(5, closing_cash.value()));
    const auto shop_facts = merchantFacts(today + 1, goods);
    const auto daily_demand = forecastDemand(today + 1, shop_facts.history, shop_facts.initial_forecast);
    const auto expected_sales = foodQuantityCeiling(daily_demand.units, Quantity(daily_demand.days));
    const auto planned_slots = std::min(terms.max_slots,
        foodQuantityCeiling(Quantity(checkedMultiply(expected_sales, 2)), Quantity(terms.units_per_labor)));
    const Money wages(std::min(closing_cash.subtract(reserve).value(),
        Money(terms.wage_per_slot).multiply(planned_slots).value()));
    std::vector<ObservedQuote> expected_wholesale;
    std::uint64_t synthetic_quote = 0;
    const auto& config = fixture_.settings.values();
    for (const auto& [key, listing] : fixture_.quotes) {
        if (listing.channel != TradeChannel::Wholesale) continue;
        const auto& supplier_plan = next_plans_.at(listing.seller);
        const auto& recipe = config.recipes.at(supplier_plan.recipe);
        const auto expected = goods.ledger().saleableQuantity(listing.seller, listing.product)
            .add(supplier_plan.planned_batches.multiply(recipe.units_per_batch));
        expected_wholesale.push_back({Quote{QuoteId(++synthetic_quote), listing.seller, listing.product, prices_.at(key),
            today + 1, today + 1, listing.channel, listing.store}, expected});
    }
    const auto outlook = planMerchantRestocking(merchant, today + 1, {shop_facts}, expected_wholesale,
        closing_cash, reserve.add(wages), Money(0), preferences, *owner.personality).front();
    next_shop_ = NextShopData{outlook.product, outlook.target, Quantity(planned_slots), wages, outlook.restock_budget, reserve};
    producers.push_back(merchant);
    for (const auto producer : goods.decisionOrder(12, std::move(producers))) {
        if (producer == merchant) {
            ObservationParameters params;
            params.purpose = "tomorrow-restocking";
            params.constraints.allowed_recipes.insert("retail-stock");
            params.constraints.max_quantity = outlook.target;
            decideTomorrow(merchant, "tomorrow-plan.retail", std::move(params), {"assign", SetOperatingPlanAction{
                "retail-stock", outlook.target, outlook.target.value() ? OperatingStatus::Active : OperatingStatus::Idle,
                outlook.target.value() ? OperatingReason::Plan : OperatingReason::Demand}}, ReasonCode::OperatingCondition);
            continue;
        }
        const auto& next = next_plans_.at(producer);
        const auto has_output = next.planned_batches.value() != 0;
        ObservationParameters params;
        params.purpose = "tomorrow-plan";
        params.constraints.allowed_recipes.insert(next.recipe);
        params.constraints.max_quantity = next.target_batches;
        decideTomorrow(producer, "tomorrow-plan", std::move(params), {"assign", SetOperatingPlanAction{next.recipe,
            next.planned_batches, has_output ? OperatingStatus::Active : OperatingStatus::Idle,
            has_output ? OperatingReason::Plan : OperatingReason::Demand}}, ReasonCode::OperatingCondition);
    }
    CommittedVillageData closing{today + 1, {}, {}};
    for (const auto& [key, row] : fixture_.quotes) {
        closing.prices.push_back({row.seller, row.product, row.channel, prices_.at(key)});
    }
    for (const auto& [actor_id, next] : next_plans_) {
        const auto& budget = next.budget;
        closing.plans.emplace(actor_id, NextProductionData{next.recipe, next.version, next.target_batches,
            next.planned_batches, budget.wages, budget.materials, budget.tools, budget.purchase_stock, budget.reserve});
    }
    closing.shops.emplace(merchant, *next_shop_);
    // The product reference uses the retail quote when available, then
    // wholesale, then producer-input. The ledger still keeps every channel.
    for (const auto channel : {TradeChannel::ProducerInput, TradeChannel::Wholesale, TradeChannel::Retail}) {
        for (const auto& entry : closing.prices) {
            if (entry.channel == channel) {
                market.registerProduct(labelFor(fixture_, entry.product), static_cast<int>(entry.price.value()));
            }
        }
    }
    goods.stageVillageClosing(std::move(closing));
    for (const auto& [actor_id, meal] : day.households.meals) people_.insert_or_assign(actor_id, meal.next);
    if (!day.economic.result) throw std::logic_error("configured village has no economic day");
    village_ = day.economic.result->village;
    operations_ = day.economic.result->operations;
}

} // namespace economy::circulation
