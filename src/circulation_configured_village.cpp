#include "circulation/configured_village.h"
#include "core/runtime_goods.h"
#include "decision/decision_execution.h"

#include <limits>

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
    const auto first_day = closing_day > 7 ? closing_day - 6 : 1;
    const auto& ledger = goods.ledger();
    const auto trades = ledger.recentTrades(first_day);
    const auto history = ledger.recentOrderHistory(first_day);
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
        for (const auto& quote : ledger.publicQuotes(day)) {
            if (quote.seller == seller && quote.product == product) locations.emplace(quote.id, quote);
        }
        for (auto at = history.rbegin(); at != history.rend(); ++at) {
            const auto& event = at->event;
            if (event.time.day < day) break;
            if (event.time.day != day ||
                (at->reason != SettlementReason::InsufficientGoods &&
                 !(at->reason == SettlementReason::None && event.state == PurchaseOrderState::PartiallyFilled))) continue;
            // A rejected retry can appear after the valid plan without changing
            // it. Only the intent's live order owns the residual; a cancellation
            // or replacement must not expose an earlier residual again.
            if (ledger.intent(event.intent_id).current_plan != event.order_id) continue;
            const auto order = ledger.order(event.order_id);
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
        fixture_.opening_cash.insert_or_assign(fixture_.registry.accountFor(id).id, household_opening_cash);
    }
    for (const auto key : {"farm", "forest", "bakery", "merchant"}) {
        fixture_.opening_cash.insert_or_assign(fixture_.registry.accountFor(actor(key)).id, enterprise_opening_cash);
    }
    fixture_.cash_total = Money(0);
    for (const auto& [account, cash] : fixture_.opening_cash) fixture_.cash_total = fixture_.cash_total.add(cash);
    initializeProjection();
}

ConfiguredVillage::ConfiguredVillage(StandardVillageInput input, VillageConditionId condition)
    : fixture_(std::move(input.fixture)), exercise_(VillageExercise::FreeMarket),
      standard_(std::move(input.policy)), condition_(condition) {
    villageConditionName(condition_);
    auto config = fixture_.settings.values();
    for (auto& [business, producer] : config.producers) {
        if (config.recipes.at(producer.recipe).output != config.products.wheat) continue;
        const Quantity baseline(producer.max_daily_batches);
        const auto intervention = experimentWheatCapacity(condition, baseline, first_intervention_day);
        if (intervention == baseline) continue;
        production_windows_.emplace(business, DatedQuantityLimit{
            first_intervention_day, last_intervention_day, baseline, intervention});
        producer.max_daily_batches = std::max(baseline.value(), intervention.value());
    }
    if (!production_windows_.empty()) fixture_.settings = validateSettings(fixture_.registry, config);
    if (changesFoodNeed(condition)) {
        food_need_window_ = DatedQuantityLimit{
            first_intervention_day, last_intervention_day, Quantity(2), Quantity(3)};
    }
    if (condition == VillageConditionId::LowLiquidity) {
        const auto lender = fixture_.registry.accountFor(fixture_.registry.institution(ActorKind::Lender)).id;
        auto& funds = fixture_.opening_cash.at(lender);
        for (const auto& [key, listing] : fixture_.quotes) {
            auto& balance = fixture_.opening_cash.at(fixture_.registry.accountFor(listing.seller).id);
            const Money reduced(balance.value() / 5);
            funds = funds.add(balance.subtract(reduced));
            balance = reduced;
        }
    }
    if (condition == VillageConditionId::PriceFloor) {
        const auto retail = std::find_if(fixture_.quotes.begin(), fixture_.quotes.end(), [](const auto& row) {
            return row.second.channel == TradeChannel::Retail;
        });
        if (retail == fixture_.quotes.end()) throw std::invalid_argument("price floor requires a food retailer");
        intervention_retail_floor_ = experimentPriceFloor(retail->second.price);
        if (intervention_retail_floor_->value() > standard_->maximum_retail_price.value()) {
            throw std::invalid_argument("intervention minimum price exceeds the registered price ceiling");
        }
    }
    initializeProjection();
}

ConfiguredVillage::ConfiguredVillage(FourPersonFixture local_fixture)
    : fixture_(std::move(local_fixture)), exercise_(VillageExercise::FreeMarket) {
    if (fixture_.registry.population() != 4) {
        throw std::invalid_argument("local village fixture must have four people");
    }
    initializeProjection();
}

const MerchantPreferenceRanges& ConfiguredVillage::merchantPreferences() const {
    return standard_ ? standard_->merchant_preferences : preferences;
}

void ConfiguredVillage::initializeProjection() {
    const auto& values = fixture_.settings.values();
    for (const auto& [id, life] : values.life) {
        people_.emplace(id, LifeState::fromSettings(fixture_.settings, id));
    }
    for (const auto& [key, quote] : fixture_.quotes) prices_.emplace(key, quote.price);
    auto manifest = standard_
        ? standard_->input_hash + "\nseed " + std::to_string(values.seed)
        : fixtureManifest(fixture_) + "exercise " + std::to_string(static_cast<unsigned>(exercise_)) + "\n";
    if (condition_ != VillageConditionId::Baseline) {
        manifest += "\ncondition ";
        manifest += villageConditionName(condition_);
    }
    const auto digest = sha256(std::vector<std::uint8_t>(manifest.begin(), manifest.end()));
    constexpr char digits[] = "0123456789abcdef";
    for (const auto byte : digest) {
        config_hash_.push_back(digits[byte >> 4]);
        config_hash_.push_back(digits[byte & 15]);
    }
    const auto initial = [&](ActorId id) {
        operations_.emplace(id, OperatingDayState{id, 0, OperatingStatus::Active, OperatingReason::Plan,
            Quantity(0), Quantity(0), 0, 0, {}});
    };
    for (const auto& [id, producer] : values.producers) initial(id);
    for (const auto& [id, merchant] : values.merchants) initial(id);
}

GoodsSetup ConfiguredVillage::goodsSetup() const {
    auto goods = fixture_.goodsSetup();
    goods.primary_production = primaryProductionRules(fixture_.settings);
    goods.processing_production = processingProductionRules(fixture_.settings);
    goods.merchant_units_per_labor = merchantHandlingRules(fixture_.settings);
    goods.require_village_checkpoints = true;
    if (standard_) {
        goods.tools = standard_->opening_tools;
        goods.configuration_fingerprint = config_hash_;
        goods.food_need_window = food_need_window_;
        goods.production_windows = production_windows_;
    }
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
    std::map<ProductId, int> prices{{config.products.wheat, 2}, {config.products.wood, 1},
        {config.products.bread, 8}, {config.products.tools, 10}};
    if (standard_) {
        for (const auto channel : {TradeChannel::ProducerInput, TradeChannel::Wholesale, TradeChannel::Retail}) {
            for (const auto& [key, quote] : fixture_.quotes) {
                if (quote.channel == channel) prices.at(quote.product) = static_cast<int>(quote.price.value());
            }
        }
    }
    for (const auto& [product, price] : prices) market.registerProduct(labelFor(fixture_, product), price);
    businesses.clear();
    for (const auto& [id, state] : operations_) {
        const auto producer = config.producers.find(id);
        const auto product = producer == config.producers.end() ? retailListing(id).second.product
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
    if (standard_) {
        government.daily_budget = standard_->government_budget;
        for (const auto& [person, life] : people_) {
            if (person.value() < standard_->first_support_recipient) continue;
            const bool eligible_for_topup = person.value() > people_.size() - standard_->household_topup_count;
            const auto support = standard_->household_support.add(Money(eligible_for_topup ? 1 : 0));
            if (support.value()) government.spending_requests.push_back({person, SpendingKind::LifeSupport, support, 0});
        }
        lender.contract_rate_basis_points = standard_->loan_basis_points;
        lender.grace_days = standard_->loan_grace_days;
    }
}

void ConfiguredVillage::install(RuntimeGoods& goods) const {
    goods.enableDecisions(run_id, config_hash_);
}

Quantity ConfiguredVillage::wheatCapacity(std::uint64_t day) const {
    return wheatCapacity(actor("farm"), day);
}

Quantity ConfiguredVillage::wheatCapacity(ActorId farm, std::uint64_t day) const {
    if (const auto window = production_windows_.find(farm); window != production_windows_.end()) return window->second.at(day);
    const auto batches = fixture_.settings.values().producers.at(farm).max_daily_batches;
    return Quantity(exercise_ == VillageExercise::WheatShock && day >= 31 && day <= 60 ? batches / 2 : batches);
}

std::vector<MaterialOffer> ConfiguredVillage::expectedProducerInputs(std::uint64_t day) const {
    const auto& config = fixture_.settings.values();
    std::vector<MaterialOffer> expected_inputs;
    std::uint64_t quote_id = 0;
    for (const auto& [key, setup] : fixture_.quotes) {
        if (setup.channel != TradeChannel::ProducerInput) continue;
        const auto& seller = config.producers.at(setup.seller);
        const auto& recipe = config.recipes.at(seller.recipe);
        const auto batches = setup.product == config.products.wheat ? wheatCapacity(setup.seller, day) : Quantity(seller.max_daily_batches);
        const auto forecast = batches.multiply(recipe.units_per_batch);
        expected_inputs.push_back({Quote{QuoteId(++quote_id), setup.seller, setup.product,
            prices_.at(key), day, day, setup.channel, setup.store}, forecast});
    }
    return expected_inputs;
}

std::map<ActorId, BusinessPlan> ConfiguredVillage::plan(std::uint64_t day, const RuntimeGoods& goods) const {
    return plan(day, goods, expectedProducerInputs(day));
}

std::map<ActorId, BusinessPlan> ConfiguredVillage::plan(std::uint64_t day, const RuntimeGoods& goods,
                                                       const std::vector<MaterialOffer>& expected_inputs) const {
    const auto& config = fixture_.settings.values();
    std::map<ActorId, BusinessPlan> plans;
    for (const auto& [actor_id, producer] : config.producers) {
        const auto& recipe = config.recipes.at(producer.recipe);
        const auto& ledger = goods.ledger();
        PlanningFacts facts{actor_id, day, day, Money(goods.cash(actor_id)),
            ledger.saleableQuantity(actor_id, recipe.output),
            standard_ ? standard_->opening_demand.at(actor_id) :
                Quantity(checkedMultiply(producer.max_daily_batches, recipe.units_per_batch)),
            purchaseHistory(goods, actor_id, recipe.output, day - 1), {}, {}, expected_inputs};
        for (const auto& [product, units] : recipe.inputs) {
            const auto held = ledger.goodsBalance(actor_id, product);
            facts.owned_material.emplace(product, held);
            const auto book = ledger.inventoryBookValue(actor_id, product).value();
            facts.owned_unit_estimate.emplace(product, Money(held.value() ? book / held.value() : 0));
        }
        facts.initial_unit_estimate = Money(2);
        if (recipe.output == config.products.wheat) facts.maximum_batches = wheatCapacity(actor_id, day);
        facts.reserve_ceiling = Money(5);
        if (standard_ && producer.procurement.count(config.products.tools)) {
            for (const auto& [key, offer] : fixture_.quotes) {
                if (offer.channel == TradeChannel::ProducerInput && offer.product == config.products.tools) {
                    facts.tool_budget_ceiling = offer.price;
                    break;
                }
            }
        }
        plans.emplace(actor_id, planProduction(fixture_.settings, facts));
    }
    return plans;
}

std::pair<std::string, FixtureQuote> ConfiguredVillage::retailListing(ActorId merchant) const {
    for (const auto& item : fixture_.quotes) {
        if (item.second.seller == merchant && item.second.channel == TradeChannel::Retail) return item;
    }
    throw std::invalid_argument("merchant is missing its retail listing");
}

MerchantProductFacts ConfiguredVillage::merchantFacts(ActorId merchant, std::uint64_t day, const RuntimeGoods& goods) const {
    const auto [key, listing] = retailListing(merchant);
    const auto product = listing.product;
    auto fixed = exercise_ == VillageExercise::FreeMarket ? std::optional<Money>{} : std::optional<Money>{Money(8)};
    auto min_price = standard_ ? standard_->minimum_retail_price : Money(5);
    if (interventionActive(day)) {
        if (condition_ == VillageConditionId::PriceFixed) fixed = listing.price;
        if (intervention_retail_floor_ && min_price.value() < intervention_retail_floor_->value()) {
            min_price = *intervention_retail_floor_;
        }
    }
    const auto max_price = standard_ ? standard_->maximum_retail_price : Money(20);
    const auto forecast = standard_ ? standard_->opening_demand.at(merchant) : Quantity(4);
    return {product, forecast, purchaseHistory(goods, merchant, product, day - 1),
        goods.ledger().saleableQuantity(merchant, product), goods.ledger().inventoryBookValue(merchant, product),
        {}, Money(5), {prices_.at(key), min_price, max_price, fixed, 500, 1000, 250, 700}};
}

VillageDay ConfiguredVillage::prepare(std::uint64_t day, const RuntimeGoods& goods, bool observe_primary_inputs) const {
    return prepareWithNotice(day, goods, observe_primary_inputs, std::nullopt);
}

VillageDay ConfiguredVillage::prepareOpeningSupplyTrial(std::uint64_t day, const RuntimeGoods& goods,
                                                        std::optional<LocalOpeningSupplyNotice> notice) const {
    const auto& ledger = goods.ledger();
    if (standard_ || day != 1 || ledger.openDay() != day ||
        ledger.lastCommittedDay() != 0 || !next_plans_.empty()) {
        throw std::invalid_argument("supply notice requires the four-person opening day");
    }
    return prepareWithNotice(day, goods, true, notice);
}

VillageDay ConfiguredVillage::prepareWithNotice(std::uint64_t day, const RuntimeGoods& goods, bool observe_primary_inputs,
                                               const std::optional<LocalOpeningSupplyNotice>& notice) const {
    const auto& settings = fixture_.settings;
    const auto capacity_offers = (next_plans_.empty() || observe_primary_inputs)
        ? expectedProducerInputs(day) : std::vector<MaterialOffer>{};
    std::optional<std::vector<MaterialOffer>> noticed_offers;
    if (notice) {
        const auto& config = settings.values();
        auto& adjusted = noticed_offers.emplace(capacity_offers);
        const auto offer = std::find_if(adjusted.begin(), adjusted.end(), [&](const MaterialOffer& candidate) {
            return candidate.quote.seller == notice->seller && candidate.quote.product == notice->product;
        });
        if (offer == adjusted.end() || notice->product == config.products.tools) {
            throw std::invalid_argument("supply notice must refer to a primary input listing");
        }
        const auto& producer = config.producers.at(notice->seller);
        const auto& recipe = config.recipes.at(producer.recipe);
        if (!recipe.inputs.empty() || recipe.output != notice->product ||
            notice->maximum.value() > offer->available.value()) {
            throw std::invalid_argument("invalid primary input supply notice");
        }
        offer->available = notice->maximum;
    }
    const auto& planning_offers = noticed_offers ? *noticed_offers : capacity_offers;
    const auto limit = standard_ ? standard_->order_limit : order_limit;
    const auto meal_limit = standard_ ? standard_->meal_limit : 64;
    const auto job_search = standard_ ? standard_->employment_search_limit : order_limit;
    VillageDay result{
        {{day, run_id, config_hash_, {0, 1500}, job_search, {}, {}}, {}},
        {day, run_id, config_hash_, {}},
        {day, run_id, config_hash_, settings, limit, {}, {}},
        {day, run_id, config_hash_, {}},
        {day, run_id, config_hash_, merchantPreferences(), limit, {}, {}},
        {day, run_id, config_hash_, settings, Money(0), meal_limit, limit, {}, people_},
        {day, {}, village_, {}}};
    if (food_need_window_) {
        for (auto& [actor, life] : result.households.people) {
            const auto need = food_need_window_->at(day);
            if (!(life.needs().food_required == need)) life = life.withScheduledFoodNeed(need);
        }
    }
    const auto plans = next_plans_.empty() ? plan(day, goods, planning_offers) : next_plans_;
    for (const auto& [actor_id, plan_for_business] : plans) {
        if (plan_for_business.day != day) throw std::logic_error("prepared operating plan belongs to another day");
        const auto& recipe = settings.values().recipes.at(plan_for_business.recipe);
        result.employment.plan.businesses.emplace(actor_id, employmentTarget(settings, plan_for_business));
        result.economic.businesses.emplace(actor_id, OperationAssessment{operations_.at(actor_id),
            plan_for_business.target_batches.multiply(recipe.units_per_batch)});
        const auto tool_product = settings.values().products.tools;
        const bool replaces_tools = standard_ && settings.values().producers.at(actor_id).procurement.count(tool_product);
        Quantity replacement(0);
        if (replaces_tools) {
            const auto tools = goods.ledger().tools();
            const auto equipped = std::any_of(tools.begin(), tools.end(), [&](const ToolRecord& tool) {
                return tool.owner == actor_id && tool.state != ToolState::Disposed;
            });
            if (!equipped) replacement = Quantity(1);
        }
        if (recipe.inputs.empty()) {
            result.primary.plans.emplace(actor_id, plan_for_business);
            if (replacement.value()) result.procurement.plans.emplace(actor_id, ProcurementPlan{plan_for_business, replacement});
        } else {
            result.procurement.plans.emplace(actor_id, ProcurementPlan{plan_for_business, replacement});
            result.processing.plans.emplace(actor_id, plan_for_business);
        }
    }
    if (observe_primary_inputs) {
        auto& observation = result.procurement.supply_observation.emplace();
        for (std::size_t i = 0; i < capacity_offers.size(); ++i) {
            const auto& offer = capacity_offers[i];
            const auto& quote = offer.quote;
            const auto primary = result.primary.plans.find(quote.seller);
            if (primary == result.primary.plans.end()) continue;
            const auto& recipe = settings.values().recipes.at(primary->second.recipe);
            if (quote.product != recipe.output || quote.product == settings.values().products.tools) continue;
            observation.sellers.push_back({quote.seller, quote.product, offer.available,
                planning_offers[i].available, planning_offers[i].quote.unit_price,
                primary->second.planned_batches.multiply(recipe.units_per_batch),
                goods.ledger().saleableQuantity(quote.seller, quote.product)});
        }
    }
    for (const auto& [actor_id, life] : people_) result.employment.plan.looking_for_work.insert(actor_id);
    if (exercise_ != VillageExercise::FreeMarket) {
        result.employment.plan.allowed_employers = {
            {actor("p0"), {actor("forest")}}, {actor("p1"), {actor("farm")}},
            {actor("p2"), {actor("merchant")}}, {actor("p3"), {actor("bakery")}}};
    }
    if (standard_ && day == 1) result.employment.plan.allowed_employers = standard_->opening_jobs;
    for (const auto& [merchant, seller] : settings.values().merchants) {
        const auto saved = next_shops_.find(merchant);
        const auto* next = saved == next_shops_.end() ? nullptr : &saved->second;
        const auto facts = merchantFacts(merchant, day, goods);
        const auto default_slots = foodQuantityCeiling(facts.initial_forecast.multiply(2), Quantity(seller.units_per_labor));
        const auto jobs = next ? next->labor_slots : Quantity(std::min(seller.max_slots, default_slots));
        const auto wage_limit = next ? next->wage_budget : Money(seller.wage_per_slot).multiply(seller.max_slots);
        result.employment.plan.businesses.emplace(merchant, EmploymentTarget{jobs, Quantity(0),
            Quantity(seller.max_slots), Money(seller.wage_per_slot), wage_limit});
        MerchantDailyPlan restocking{{facts}, next ? next->reserve : Money(5), Money(0)};
        if (next) {
            restocking.confirmed_target.emplace(next->product, next->target_stock);
            restocking.confirmed_stock_budget = next->stock_budget;
        }
        result.restock.merchants.emplace(merchant, std::move(restocking));
        result.economic.businesses.emplace(merchant, OperationAssessment{operations_.at(merchant), facts.initial_forecast});
    }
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
        const auto& values = fixture_.settings.values().food_units;
        std::optional<Money> estimate;
        for (const auto& [key, row] : fixture_.quotes) {
            if (row.channel != TradeChannel::Retail) continue;
            const auto conversion = values.find(row.product);
            if (conversion == values.end()) continue;
            const auto need = food_need_window_ ? food_need_window_->at(day) : people_.at(person).needs().food_required;
            const auto units = foodQuantityCeiling(need, Quantity(conversion->second));
            const auto cost = prices_.at(key).multiply(units);
            if (!estimate || cost.value() < estimate->value()) estimate = cost;
        }
        return estimate.value_or(Money(0));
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
    const auto loan_limit = standard_ ? standard_->loan_limit : Money(100);
    const auto income = goods.ledger().recentIncome(recent);
    const auto trades = goods.ledger().recentTrades(recent);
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
        params.public_loans.push_back({LoanOfferId(1), *lender.id, loan_limit, lender.contract_rate_basis_points,
            day, 1, lender.grace_days});
        const auto request = makeBorrowingRequest(fixture_.registry, goods.ledger(),
            draftFor(goods, config_hash_, person, 2, "food-loan", std::move(params)), food_cost(person), Money(0),
            flow, {loan_limit, {1000, 5000}, 4000});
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
    std::vector<ActorId> businesses;
    for (const auto& [merchant, rule] : fixture_.settings.values().merchants) {
        const auto facts = merchantFacts(merchant, day + 1, goods);
        const auto wages = Money(rule.wage_per_slot).multiply(rule.max_slots);
        std::optional<Money> acquisition;
        for (const auto& [key, row] : fixture_.quotes) {
            if (row.channel != TradeChannel::Wholesale || row.product != facts.product) continue;
            if (!acquisition || prices_.at(key).value() < acquisition->value()) acquisition = prices_.at(key);
        }
        const auto stock = acquisition.value_or(Money(0)).multiply(facts.initial_forecast.value());
        if (!goods.freezeBusinessFinance(merchant, std::min(goods.cash(merchant), wages.add(stock).value()), 11)) {
            throw std::logic_error("merchant working reserve could not be frozen");
        }
        businesses.push_back(merchant);
    }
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
    closeWithPrice(day, goods, market, std::nullopt);
}

void ConfiguredVillage::closeWithLocalWholesalePrice(VillageDay& day, RuntimeGoods& goods, Market& market,
                                                      LocalWholesalePrice price) {
    const auto today = day.households.day;
    if (standard_) throw std::invalid_argument("local wholesale comparison does not support the standard village");
    if (today != 3 || goods.ledger().openDay() != today || price.effective_day != 4 ||
        !price.price.value() || price.price.value() > std::numeric_limits<int>::max() ||
        price.product != fixture_.settings.values().products.bread) {
        throw std::invalid_argument("local wholesale comparison requires the four-person day-three close");
    }
    if (goods.hasStagedVillageClosing()) {
        throw std::invalid_argument("local wholesale comparison cannot change a staged closing");
    }
    const auto published = goods.ledger().findQuote(price.seller, price.product, today, TradeChannel::Wholesale);
    const auto listing = std::find_if(fixture_.quotes.begin(), fixture_.quotes.end(), [&](const auto& row) {
        return row.second.seller == price.seller && row.second.product == price.product &&
            row.second.channel == TradeChannel::Wholesale;
    });
    if (!published || listing == fixture_.quotes.end() || !day.economic.result) {
        throw std::invalid_argument("local wholesale comparison requires today's settled village and matching quote");
    }
    closeWithPrice(day, goods, market, price);
}

void ConfiguredVillage::closeWithPrice(VillageDay& day, RuntimeGoods& goods, Market& market,
                                      const std::optional<LocalWholesalePrice>& local_price) {
    const auto today = day.households.day;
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

    const auto& config = fixture_.settings.values();
    std::map<ActorId, MerchantProductFacts> price_observations;
    for (const auto& [merchant, terms] : config.merchants) {
        price_observations.emplace(merchant, merchantFacts(merchant, today + 1, goods));
    }
    std::map<ActorId, std::vector<std::string>> price_owners;
    for (const auto& [key, listing] : fixture_.quotes) price_owners[listing.seller].push_back(key);
    std::vector<ActorId> sellers;
    for (const auto& [seller_id, keys] : price_owners) sellers.push_back(seller_id);
    auto next_prices = prices_;
    for (const auto seller_id : goods.decisionOrder(12, std::move(sellers))) {
        for (const auto& key : price_owners.at(seller_id)) {
            const auto& listing = fixture_.quotes.at(key);
            SetNextPriceAction proposed{listing.product, listing.channel, prices_.at(key), today + 1};
            if (local_price && listing.channel == TradeChannel::Wholesale &&
                local_price->seller == listing.seller && local_price->product == listing.product) {
                proposed.unit_price = local_price->price;
            }
            auto bound = std::make_pair(proposed.unit_price, proposed.unit_price);
            if (listing.channel == TradeChannel::Retail) {
                const auto& facts = price_observations.at(seller_id);
                const auto& seller = fixture_.registry.actor(seller_id);
                const auto& owner = fixture_.registry.actor(*seller.owner_person_id);
                proposed = planMerchantNextPrice(today, facts, merchantPreferences(), *owner.personality);
                bound = std::make_pair(facts.price.minimum, facts.price.maximum);
            }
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
    std::vector<ObservedQuote> expected_wholesale;
    std::uint64_t synthetic_quote = 0;
    for (const auto& [key, listing] : fixture_.quotes) {
        if (listing.channel != TradeChannel::Wholesale) continue;
        const auto& supplier_plan = next_plans_.at(listing.seller);
        const auto& recipe = config.recipes.at(supplier_plan.recipe);
        const auto expected = goods.ledger().saleableQuantity(listing.seller, listing.product)
            .add(supplier_plan.planned_batches.multiply(recipe.units_per_batch));
        expected_wholesale.push_back({Quote{QuoteId(++synthetic_quote), listing.seller, listing.product, prices_.at(key),
            today + 1, today + 1, listing.channel, listing.store}, expected});
    }
    next_shops_.clear();
    for (const auto& [merchant, terms] : config.merchants) {
        const auto& seller = fixture_.registry.actor(merchant);
        const auto& owner = fixture_.registry.actor(*seller.owner_person_id);
        const auto closing_cash = Money(goods.cash(merchant));
        const Money reserve(std::min<std::int64_t>(5, closing_cash.value()));
        const auto facts = merchantFacts(merchant, today + 1, goods);
        const auto daily_demand = forecastDemand(today + 1, facts.history, facts.initial_forecast);
        const auto expected_sales = foodQuantityCeiling(daily_demand.units, Quantity(daily_demand.days));
        const auto planned_slots = std::min(terms.max_slots,
            foodQuantityCeiling(Quantity(checkedMultiply(expected_sales, 2)), Quantity(terms.units_per_labor)));
        const Money wages(std::min(closing_cash.subtract(reserve).value(),
            Money(terms.wage_per_slot).multiply(planned_slots).value()));
        const auto outlook = planMerchantRestocking(merchant, today + 1, {facts}, expected_wholesale,
            closing_cash, reserve.add(wages), Money(0), merchantPreferences(), *owner.personality).front();
        next_shops_.emplace(merchant, NextShopData{outlook.product, outlook.target, Quantity(planned_slots),
            wages, outlook.restock_budget, reserve});
        producers.push_back(merchant);
    }
    for (const auto producer : goods.decisionOrder(12, std::move(producers))) {
        if (const auto merchant = next_shops_.find(producer); merchant != next_shops_.end()) {
            const auto target = merchant->second.target_stock;
            ObservationParameters params;
            params.purpose = "tomorrow-restocking";
            params.constraints.allowed_recipes.insert("retail-stock");
            params.constraints.max_quantity = target;
            decideTomorrow(producer, "tomorrow-plan.retail", std::move(params), {"assign", SetOperatingPlanAction{
                "retail-stock", target, target.value() ? OperatingStatus::Active : OperatingStatus::Idle,
                target.value() ? OperatingReason::Plan : OperatingReason::Demand}}, ReasonCode::OperatingCondition);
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
    closing.shops = next_shops_;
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
