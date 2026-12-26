#include "circulation/configured_village.h"
#include "circulation/food_recovery_window.h"

#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <tuple>

namespace economy::circulation {
namespace {

struct Cell {
    const char* name;
    bool disrupt_supply;
    bool disrupt_wage;
    bool keep_wage_disrupted = false;
    bool observe = true;
    VillageExercise price_exercise = VillageExercise::FreeMarket;
    std::optional<Money> day_four_wholesale{};
    bool observe_restock_limits = false;
    bool verify_wholesale_rejections = false;
    bool suspend_day_four_owner_work = false;
};

struct DayObservation {
    std::int64_t reference_price;
    std::int64_t opening_cash;
    std::int64_t before_purchase;
    std::int64_t replenished;
    bool has_stock;
    std::int64_t spending;
    std::int64_t fulfilled;
    std::int64_t wholesale_price;
    std::int64_t net_wage;
    std::int64_t tax;
    std::int64_t support;
    std::int64_t loan_principal;
    std::int64_t resident_closing_cash;
    std::int64_t restock_spending;
    std::int64_t shop_closing_cash;
    std::int64_t shop_closing_stock;
    std::int64_t wholesale_closing_stock;
    std::int64_t shop_sales;
    std::int64_t shop_cost_of_sales;
    std::int64_t shop_profit;
    std::int64_t shop_opening_cash;
    std::int64_t shop_opening_stock;
    std::int64_t supplier_opening_cash;
    std::int64_t supplier_opening_stock;
    std::int64_t supplier_closing_cash;
    std::int64_t debt_remaining;
    std::optional<MerchantRestockLimits> restock_limits;
    std::int64_t confirmed_restock_budget;
    std::int64_t funds_after_reserves;
    std::int64_t household_opening_stock;
    std::int64_t household_closing_stock;
    std::int64_t household_purchases;
    std::int64_t household_consumption;
    bool has_seller_capacity;
    std::int64_t shop_labor_allocated;
    std::int64_t shop_labor_used;
};

struct Result {
    std::string first_day_journal;
    std::string before_wholesale_change;
    std::string journal;
    std::vector<DayObservation> days;
    std::vector<CommittedFoodPoint> committed_food;
    std::vector<std::int64_t> committed_debt;
    std::string third_day_journal;
    std::string fourth_day_journal;
};

std::string readJournal(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void runCell(const Cell& cell, Result& result, std::uint64_t days = 4) {
    ConfiguredVillage village(Money(0), Money(100), cell.price_exercise);
    const auto& fixture = village.fixture();
    const auto actor = [&](const char* key) { return fixture.registry.actorByKey(key).id; };
    const auto resident = actor("p1"), employer = actor("farm"), supplier = actor("bakery"),
               shop = actor("merchant"), gov = actor("government"), creditor = actor("lender");
    const auto bread = fixture.settings.values().products.bread;
    auto initial = village.goodsSetup();
    initial.balances.emplace(std::make_pair(supplier, bread), Quantity(8));
    initial.book_values.emplace(std::make_pair(supplier, bread), Money(32));
    for (const auto& row : fixture.settings.values().life) {
        if (row.first != resident) initial.balances.emplace(std::make_pair(row.first, bread), Quantity(4));
    }
    auto cash = fixture.opening_cash;
    const auto account = [&](ActorId id) { return fixture.registry.accountFor(id).id; };
    cash.at(account(supplier)) = cash.at(account(supplier)).subtract(Money(60));
    cash.at(account(gov)) = Money(30);
    cash.at(account(creditor)) = Money(30);
    auto goods = std::make_shared<RuntimeGoods>(fixture.registry, std::move(initial), fixture.product_labels,
                                               cash, fixture.fiscal);
    std::vector<Person> people;
    std::vector<Business> businesses;
    Government government;
    LoanProvider lender;
    Market market;
    std::vector<TradeRoute> routes;
    village.initialize(people, businesses, government, lender, market);
    village.install(*goods);
    market.bindGoods(goods);
    for (auto& person : people) person.runtime_goods = goods;
    for (auto& business : businesses) business.runtime_goods = goods;
    government.runtime_goods = lender.runtime_goods = goods;
    lender.contract_rate_basis_points = 0;
    const auto buyer = std::find_if(people.begin(), people.end(), [&](const auto& p) { return p.id == resident; });
    ASSERT_NE(buyer, people.end());

    const auto path = std::filesystem::temp_directory_path() /
        ("ewi-recovery-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".journal");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    goods->startJournal(std::make_shared<SettlementJournal>(path), "ewi-recovery");
    ASSERT_EQ(goods->totalCash(), fixture.cash_total.value());

    for (std::uint64_t day = 1; day <= days; ++day) {
        SCOPED_TRACE(testing::Message() << cell.name << " day " << day);
        const bool suppress_supply = day == 2 && cell.disrupt_supply;
        const bool suppress_wage = (day == 2 && cell.disrupt_wage) || (day >= 3 && cell.keep_wage_disrupted);
        const bool suspend_shop_work = day == 4 && cell.suspend_day_four_owner_work;
        const bool financing = day == 4 && !cell.keep_wage_disrupted;
        const auto prior_accounts = goods->accounting(shop);
        const auto household_stock = goods->balance(resident, "パン");
        const auto household_cash = goods->cash(resident), employer_cash = goods->cash(employer),
                   supplier_cash = goods->cash(supplier), government_cash = goods->cash(gov),
                   lender_cash = goods->cash(creditor), shop_cash = goods->cash(shop),
                   supplier_stock = goods->balance(supplier, "パン"), shop_stock = goods->balance(shop, "パン");
        government.daily_budget = financing ? 2 : 0;
        government.spending_requests.clear();
        if (financing) government.spending_requests.push_back({resident, SpendingKind::LifeSupport, Money(2), 1});

        goods->beginDay(day);
        auto stages = village.prepare(day, *goods);
        stages.households.observe_food_budget = cell.observe;
        stages.restock.observe_limits = cell.observe_restock_limits;
        ASSERT_EQ(stages.households.retail.size(), 1U);
        const auto price = stages.households.retail.front().price.value();
        ASSERT_EQ(stages.restock.wholesale.size(), 1U);
        const auto wholesale_price = stages.restock.wholesale.front().price.value();
        stages.primary.plans.clear();
        stages.procurement.plans.clear();
        stages.processing.plans.clear();
        auto& employment = stages.employment.plan;
        employment.businesses.clear();
        employment.looking_for_work.clear();
        employment.allowed_employers.clear();
        employment.businesses.emplace(shop, EmploymentTarget{
            Quantity(1), Quantity(suspend_shop_work ? 0 : 1), Quantity(1), Money(2), Money(0)});
        if (!suppress_wage) {
            employment.businesses.emplace(employer, EmploymentTarget{Quantity(1), Quantity(0), Quantity(1), Money(9), Money(9)});
            employment.looking_for_work.insert(resident);
            employment.allowed_employers.emplace(resident, std::set<ActorId>{employer});
        }
        if (suppress_supply) {
            stages.restock.merchants.clear();
        } else {
            auto& restock = stages.restock.merchants.at(shop);
            restock.confirmed_target.insert_or_assign(bread, Quantity(1));
            restock.confirmed_stock_budget = Money(20);
        }
        auto pipeline = stages.stages();
        pipeline.funding = [&] {
            if (financing && !lender.provideLoan(&*buyer, 3, 2)) throw std::logic_error("trial loan did not settle");
        };
        pipeline.distribution = [] {};
        ASSERT_TRUE(simulateDay(people, businesses, market, government, lender, routes, nullptr, std::move(pipeline)));
        if (day == 3 && cell.observe_restock_limits) {
            result.before_wholesale_change = readJournal(path);
            ASSERT_FALSE(result.before_wholesale_change.empty());
        }
        if (cell.verify_wholesale_rejections && (day == 2 || day == 3)) {
            const auto invalid = [&](LocalWholesalePrice setting) {
                const auto snapshot = readJournal(path);
                const auto version = goods->ledger().stateVersion();
                EXPECT_THROW(village.closeWithLocalWholesalePrice(stages, *goods, market, setting), std::invalid_argument);
                EXPECT_EQ(goods->ledger().stateVersion(), version);
                EXPECT_EQ(readJournal(path), snapshot);
            };
            if (day == 2) {
                invalid({supplier, bread, 4, Money(4)});
            } else {
                invalid({supplier, bread, 3, Money(4)});
                invalid({employer, bread, 4, Money(4)});
                invalid({supplier, fixture.settings.values().products.wheat, 4, Money(4)});
                invalid({supplier, bread, 4, Money(0)});
                invalid({supplier, bread, 4, Money(static_cast<std::int64_t>(std::numeric_limits<int>::max()) + 1)});
            }
        }
        if (cell.day_four_wholesale && day == 3) {
            village.closeWithLocalWholesalePrice(stages, *goods, market, {supplier, bread, 4, *cell.day_four_wholesale});
        } else {
            village.close(stages, *goods, market);
        }
        if (day == 3 && cell.verify_wholesale_rejections) {
            const auto staged = readJournal(path);
            const auto version = goods->ledger().stateVersion();
            EXPECT_THROW(village.closeWithLocalWholesalePrice(stages, *goods, market, (LocalWholesalePrice{
                supplier, bread, 4, Money(8)})), std::invalid_argument);
            EXPECT_EQ(goods->ledger().stateVersion(), version);
            EXPECT_EQ(readJournal(path), staged);
        }
        goods->commitDay(day);

        ASSERT_EQ(goods->ledger().lastCommittedDay(), day);
        ASSERT_TRUE(goods->audit());
        EXPECT_EQ(goods->totalCash(), fixture.cash_total.value());
        if (day == 1) {
            result.first_day_journal = readJournal(path);
            ASSERT_FALSE(result.first_day_journal.empty());
        }
        if (day == 3 && cell.observe_restock_limits) {
            result.third_day_journal = readJournal(path);
            ASSERT_FALSE(result.third_day_journal.empty());
        }
        if (day == 4) {
            result.fourth_day_journal = readJournal(path);
            ASSERT_FALSE(result.fourth_day_journal.empty());
        }
        std::int64_t gross = 0, tax = 0, wage_net = 0, support = 0, principal = 0;
        std::int64_t shop_allocated = 0, shop_used = 0;
        const auto& ledger = goods->ledger();
        if (cell.observe_restock_limits) {
            for (const auto& row : goods->laborHistory()) {
                if (row.time.day != day || row.employer != shop) continue;
                EXPECT_EQ(row.worker, *fixture.registry.actor(shop).owner_person_id);
                EXPECT_EQ(row.wage, Money(0));
                if (row.kind == LaborEntryKind::Allocated) shop_allocated += row.units.value();
                if (row.kind == LaborEntryKind::Consumed) shop_used += row.units.value();
            }
            const auto quote = ledger.findQuote(supplier, bread, day, TradeChannel::Wholesale);
            ASSERT_TRUE(quote);
            EXPECT_EQ(quote->unit_price.value(), wholesale_price);
            if (day == 3 && cell.day_four_wholesale) {
                ASSERT_TRUE(ledger.lastCommittedData().village);
                const auto& next = *ledger.lastCommittedData().village;
                EXPECT_EQ(next.effective_day, 4U);
                const auto row = std::find_if(next.prices.begin(), next.prices.end(), [&](const auto& price_row) {
                    return price_row.seller == supplier && price_row.product == bread &&
                        price_row.channel == TradeChannel::Wholesale;
                });
                ASSERT_NE(row, next.prices.end());
                EXPECT_EQ(row->price, *cell.day_four_wholesale);
            }
        }
        for (const auto& x : goods->incomeHistory()) {
            if (x.time.day != day) continue;
            EXPECT_EQ(x.time.phase, 3U);
            EXPECT_EQ(x.payer, employer);
            EXPECT_EQ(x.recipient, resident);
            EXPECT_EQ(x.kind, IncomeKind::Wage);
            gross += x.gross.value();
            tax += x.tax.value();
            wage_net += x.net.value();
        }
        EXPECT_EQ(gross, suppress_wage ? 0 : 9);
        EXPECT_EQ(wage_net, gross - tax);
        for (const auto& x : goods->spendingHistory()) {
            if (x.time.day != day) continue;
            EXPECT_EQ(x.time.phase, 2U);
            EXPECT_EQ(x.kind, SpendingKind::LifeSupport);
            EXPECT_EQ(x.recipient, resident);
            support += x.paid.value();
        }
        EXPECT_EQ(support, financing ? 2 : 0);
        for (const auto& x : goods->loanHistory()) {
            if (x.time.day != day) continue;
            const auto loan = ledger.loan(x.loan_id);
            EXPECT_EQ(loan.borrower, resident);
            EXPECT_EQ(loan.lender, creditor);
            EXPECT_EQ(x.time.phase, 2U);
            EXPECT_EQ(x.kind, LoanEntryKind::Originated);
            EXPECT_EQ(loan.original_principal, Money(3));
            EXPECT_EQ(loan.principal, Money(3));
            EXPECT_EQ(loan.accrued_interest, Money(0));
            EXPECT_EQ(loan.state, LoanState::Active);
            principal += x.principal.value();
        }
        EXPECT_EQ(principal, financing ? 3 : 0);
        EXPECT_EQ(goods->loans().size(), day >= 4 && !cell.keep_wage_disrupted ? 1U : 0U);
        std::int64_t residual_debt = 0;
        for (const auto& loan : goods->loans()) {
            if (loan.borrower == resident) residual_debt += loan.principal.value() + loan.accrued_interest.value();
        }

        std::int64_t acquired = 0, wholesale_cost = 0, purchased = 0, spending = 0;
        for (const auto& x : goods->trades()) {
            if (x.time.day != day) continue;
            EXPECT_EQ(x.product, bread);
            if (x.time.phase == 7) {
                EXPECT_EQ(x.buyer, shop);
                EXPECT_EQ(x.seller, supplier);
                acquired += x.quantity.value();
                wholesale_cost += x.amount.value();
            } else {
                EXPECT_EQ(x.time.phase, 8U);
                EXPECT_EQ(x.buyer, resident);
                EXPECT_EQ(x.seller, shop);
                EXPECT_EQ(x.unit_price.value(), price);
                purchased += x.quantity.value();
                spending += x.amount.value();
            }
        }
        const auto restocked = stages.restock.results.find(shop);
        std::optional<MerchantRestockLimits> limits;
        ASSERT_EQ(restocked != stages.restock.results.end(), !suppress_supply);
        if (restocked != stages.restock.results.end()) {
            const auto row = restocked->second.secured.find(bread);
            EXPECT_EQ(row == restocked->second.secured.end() ? 0 : row->second.value(), acquired);
            EXPECT_EQ(restocked->second.spending.value(), wholesale_cost);
            if (cell.observe_restock_limits) {
                limits = restocked->second.observed_limits.at(bread);
                EXPECT_LE(acquired, limits->desired.value());
                EXPECT_LE(wholesale_cost, limits->usable_budget.value());
                for (const auto& x : goods->trades()) {
                    if (x.time.day == day && x.time.phase == 7) EXPECT_EQ(x.unit_price.value(), wholesale_price);
                }
            } else {
                EXPECT_TRUE(restocked->second.observed_limits.empty());
            }
        }
        EXPECT_LE(acquired, suppress_supply ? 0 : std::max<std::int64_t>(0, 1 - shop_stock));
        EXPECT_EQ(goods->balance(supplier, "パン"), supplier_stock - acquired);
        EXPECT_EQ(goods->balance(shop, "パン"), shop_stock + acquired - purchased);
        EXPECT_EQ(goods->cash(resident), household_cash + wage_net + support + principal - spending);
        EXPECT_EQ(goods->cash(employer), employer_cash - gross);
        EXPECT_EQ(goods->cash(gov), government_cash + tax - support);
        EXPECT_EQ(goods->cash(creditor), lender_cash - principal);
        EXPECT_EQ(goods->cash(supplier), supplier_cash + wholesale_cost);
        EXPECT_EQ(goods->cash(shop), shop_cash + spending - wholesale_cost);
        const auto accounts = goods->accounting(shop);
        const auto shop_sales = accounts.sales.subtract(prior_accounts.sales).value();
        const auto cost_of_sales = accounts.cost_of_sales.subtract(prior_accounts.cost_of_sales).value();
        std::int64_t book_sold = 0, consumed_bread = 0;
        for (const auto& row : goods->costHistory()) {
            if (row.time.day == day && row.actor == shop && row.product == bread && row.kind == CostEntryKind::Sale) {
                book_sold += row.cost.value();
            }
        }
        EXPECT_EQ(shop_sales, spending);
        EXPECT_EQ(cost_of_sales, book_sold);
        for (const auto& entry : ledger.goodsHistory()) {
            if (entry.time.day == day && entry.time.phase == 9 && entry.actor_id == resident &&
                entry.product_id == bread && entry.kind == GoodsEntryKind::Consumption) {
                consumed_bread += entry.quantity.value();
            }
        }
        EXPECT_EQ(goods->balance(resident, "パン"), household_stock + purchased - consumed_bread);
        const auto& bought = stages.households.purchases.at(resident);
        EXPECT_EQ(bought.spending.value(), spending);
        const auto meal = ledger.lastCommittedLife(resident);
        ASSERT_TRUE(meal);
        EXPECT_EQ(meal->need, Quantity(2));
        EXPECT_EQ(meal->fulfilled, bought.secured);
        result.committed_food.push_back({ledger.lastCommittedDay(), meal->need, meal->fulfilled});
        result.committed_debt.push_back(residual_debt);
        if (day > 4 && !cell.keep_wage_disrupted) {
            ASSERT_EQ(goods->loans().size(), 1U);
            EXPECT_EQ(goods->loans().front().principal, Money(3));
            EXPECT_EQ(goods->loans().front().accrued_interest, Money(0));
        }
        if (!cell.observe) {
            EXPECT_FALSE(bought.budget_observation);
            continue;
        }
        ASSERT_TRUE(bought.budget_observation);
        const auto& budget = *bought.budget_observation;
        ASSERT_TRUE(budget.reference_cost);
        EXPECT_EQ(budget.reference_cost->value(), price);
        EXPECT_EQ(budget.need_to_buy, Quantity(2));
        EXPECT_EQ(budget.opening_cash.value(), household_cash + wage_net + support + principal);
        EXPECT_TRUE(budget.has_priced_offer);
        EXPECT_EQ(budget.has_seller_capacity, !suspend_shop_work);
        EXPECT_EQ(budget.has_stock, shop_stock + acquired > 0);

        ASSERT_TRUE(ledger.lastCommittedData().economy);
        const auto& reasons = ledger.lastCommittedData().economy->shortfalls.at(resident);
        const auto reason = [&](FoodShortfallReason what) {
            const auto found = reasons.find(what);
            return found == reasons.end() ? 0 : found->second.value();
        };
        std::int64_t shortage = 0;
        for (const auto& row : reasons) shortage += row.second.value();
        EXPECT_EQ(shortage, meal->shortage.value());
        if (day == 1) {
            EXPECT_EQ(meal->fulfilled, Quantity(2));
        }
        if (day == 2) {
            ASSERT_EQ(budget.has_stock, !cell.disrupt_supply);
            ASSERT_EQ(budget.opening_cash.value() < price, cell.disrupt_wage);
            if (cell.disrupt_wage) {
                EXPECT_EQ(reason(FoodShortfallReason::CashShortage), 2);
            } else if (cell.disrupt_supply) {
                EXPECT_EQ(reason(FoodShortfallReason::StockShortage), 2);
            } else {
                EXPECT_TRUE(reasons.empty());
                EXPECT_EQ(meal->fulfilled, Quantity(2));
            }
        }
        std::int64_t funds_after_reserves = 0;
        if (!suppress_supply) {
            const auto& plan = stages.restock.merchants.at(shop);
            // No wages or financing are paid to this shop before restocking in the fixture.
            funds_after_reserves = std::max<std::int64_t>(
                0, shop_cash - plan.tomorrow_reserve.add(plan.repayment_reserve).value());
        }
        result.days.push_back({price, household_cash, budget.opening_cash.value(), acquired, budget.has_stock,
                               spending, meal->fulfilled.value(), wholesale_price, wage_net, tax, support, principal,
                               goods->cash(resident), wholesale_cost, goods->cash(shop), goods->balance(shop, "パン"),
                               goods->balance(supplier, "パン"), shop_sales, cost_of_sales,
                               accounts.profit - prior_accounts.profit, shop_cash, shop_stock, supplier_cash,
                               supplier_stock, goods->cash(supplier), residual_debt, limits,
                               suppress_supply ? 0 : stages.restock.merchants.at(shop).confirmed_stock_budget->value(),
                               funds_after_reserves,
                               household_stock, goods->balance(resident, "パン"), purchased, consumed_bread,
                               budget.has_seller_capacity, shop_allocated, shop_used});
        std::cout << "EWI_RECOVERY," << cell.name << ',' << day << ',' << price << ',' << household_cash << ','
                  << wage_net << ',' << tax << ',' << support << ',' << principal << ',' << budget.opening_cash.value()
                  << ',' << budget.has_stock << ',' << acquired << ',' << spending << ',' << goods->cash(resident)
                  << ',' << meal->fulfilled.value() << ',' << reason(FoodShortfallReason::StockShortage)
                  << ',' << reason(FoodShortfallReason::CashShortage) << ',' << wholesale_price;
        for (const auto& row : reasons) {
            std::cout << ',' << static_cast<int>(row.first) << ':' << row.second.value();
        }
        std::cout << '\n';
    }
    result.journal = readJournal(path);
    ASSERT_FALSE(result.journal.empty());
}

TEST(EwiRecoveryTest, FollowsCommittedRelapseAndCensoringBeyondInitialRelease) {
    const Cell cells[] = {{"control-window", false, false}, {"supply-window", true, false},
                          {"cash-window", false, true}, {"both-window", true, true},
                          {"supply-only-window", true, true, true}};
    for (const auto& cell : cells) {
        SCOPED_TRACE(cell.name);
        Result short_run, extended;
        ASSERT_NO_FATAL_FAILURE(runCell(cell, short_run));
        ASSERT_NO_FATAL_FAILURE(runCell(cell, extended, 8));
        EXPECT_EQ(short_run.journal, extended.fourth_day_journal);
        ASSERT_EQ(extended.committed_food.size(), 8U);
        ASSERT_EQ(extended.committed_debt.size(), 8U);
        ASSERT_EQ(extended.days.size(), 8U);
        const auto window = measureFoodRecovery(
            {extended.committed_food.begin() + 1, extended.committed_food.end()}, 3);
        EXPECT_EQ(window.observed_through, 8U);
        EXPECT_EQ(window.first_shortfall, cell.disrupt_supply || cell.disrupt_wage ? 2U : 4U);
        const auto print = [](const auto& day) { return day ? std::to_string(*day) : "none"; };
        std::cout << "RECOVERY_WINDOW," << cell.name << ',' << print(window.first_shortfall) << ','
                  << print(window.first_full_after_shortfall) << ',' << print(window.first_sustained_full)
                  << ',' << print(window.first_relapse) << ',' << window.longest_full_run << ','
                  << window.longest_full_run_after_shortfall << ','
                  << window.first_full_right_censored() << ',' << window.first_relapse_right_censored()
                  << ',' << window.observed_through << '\n';
        for (std::size_t i = 0; i < extended.days.size(); ++i) {
            const auto& point = extended.committed_food[i];
            const auto& d = extended.days[i];
            std::cout << "RECOVERY_WINDOW_DAY," << cell.name << ',' << point.day << ',' << point.fulfilled.value()
                      << ',' << d.reference_price << ',' << d.wholesale_price << ',' << d.resident_closing_cash
                      << ',' << d.shop_closing_cash << ',' << d.wholesale_closing_stock << ',' << d.replenished
                      << ',' << d.net_wage << ',' << d.support << ',' << d.loan_principal
                      << ',' << extended.committed_debt[i] << '\n';
        }
    }
}

TEST(EwiRecoveryTest, DistinguishesMissingEventsAndValidatesRecoveryObservations) {
    const auto sample = [](std::uint64_t day, std::int64_t food) {
        return CommittedFoodPoint{day, Quantity(2), Quantity(food)};
    };
    EXPECT_THROW(measureFoodRecovery({}, 3), std::invalid_argument);
    EXPECT_THROW(measureFoodRecovery({sample(2, 1), sample(4, 2)}, 3), std::invalid_argument);
    EXPECT_THROW(measureFoodRecovery({sample(2, 3)}, 3), std::invalid_argument);
    EXPECT_THROW(measureFoodRecovery({sample(2, 1)}, 0), std::invalid_argument);
    const auto healthy = measureFoodRecovery({sample(2, 2), sample(3, 2)}, 3);
    EXPECT_FALSE(healthy.first_shortfall);
    EXPECT_EQ(healthy.longest_full_run, 2U);
    EXPECT_EQ(healthy.longest_full_run_after_shortfall, 0U);
    EXPECT_FALSE(healthy.first_full_right_censored());
    const auto shortfall = measureFoodRecovery({sample(2, 1), sample(3, 0)}, 3);
    EXPECT_TRUE(shortfall.first_full_right_censored());
    EXPECT_FALSE(shortfall.first_relapse_right_censored());
    const auto sustained = measureFoodRecovery({sample(2, 1), sample(3, 2), sample(4, 2), sample(5, 2)}, 3);
    EXPECT_EQ(sustained.first_full_after_shortfall, 3U);
    EXPECT_EQ(sustained.first_sustained_full, 5U);
    EXPECT_TRUE(sustained.first_relapse_right_censored());
    const auto relapsed = measureFoodRecovery({sample(2, 1), sample(3, 2), sample(4, 2), sample(5, 1)}, 3);
    EXPECT_EQ(relapsed.first_relapse, 5U);
    EXPECT_FALSE(relapsed.first_sustained_full);
    EXPECT_FALSE(relapsed.first_relapse_right_censored());
    const auto late_shortage = measureFoodRecovery({sample(2, 2), sample(3, 2), sample(4, 1), sample(5, 2)}, 3);
    EXPECT_EQ(late_shortage.longest_full_run, 2U);
    EXPECT_EQ(late_shortage.longest_full_run_after_shortfall, 1U);
}

TEST(EwiRecoveryTest, SeparatesShocksAndFollowsCommittedFoodAndCashAfterRelease) {
    const Cell cases[] = {{"control", false, false}, {"supply", true, false}, {"cash", false, true},
                          {"both", true, true}, {"supply-only-release", true, true, true}};
    Result control;
    ASSERT_NO_FATAL_FAILURE(runCell(cases[0], control));
    ASSERT_EQ(control.days.size(), 4U);
    for (std::size_t i = 1; i < std::size(cases); ++i) {
        Result comparison;
        ASSERT_NO_FATAL_FAILURE(runCell(cases[i], comparison));
        ASSERT_EQ(comparison.days.size(), 4U);
        EXPECT_EQ(comparison.first_day_journal, control.first_day_journal);
        const auto values = [](const DayObservation& x) {
            return std::tie(x.reference_price, x.opening_cash, x.before_purchase, x.replenished, x.has_stock,
                            x.spending, x.fulfilled);
        };
        EXPECT_EQ(values(comparison.days[0]), values(control.days[0]));
        EXPECT_EQ(comparison.days[1].reference_price, control.days[1].reference_price);
    }
    Result unobserved;
    ASSERT_NO_FATAL_FAILURE(runCell({"control-off", false, false, false, false}, unobserved));
    EXPECT_EQ(unobserved.journal, control.journal);
}


TEST(EwiRecoveryTest, ComparesEndogenousAndFixedRetailPriceUnderTheSameRestockingRules) {
    Result endogenous, fixed;
    ASSERT_NO_FATAL_FAILURE(runCell({"endogenous", false, false}, endogenous));
    ASSERT_NO_FATAL_FAILURE(runCell({"fixed", false, false, false, true, VillageExercise::Control}, fixed));
    ASSERT_EQ(endogenous.days.size(), 4U);
    ASSERT_EQ(fixed.days.size(), endogenous.days.size());
    const auto same_nonprice = [](const DayObservation& day) {
        return std::tie(day.wholesale_price, day.net_wage, day.tax, day.support, day.loan_principal);
    };
    const auto same_day1 = [&](const DayObservation& day) {
        return std::tuple_cat(same_nonprice(day), std::tie(day.reference_price, day.opening_cash, day.before_purchase,
            day.replenished, day.has_stock, day.spending, day.fulfilled, day.resident_closing_cash, day.restock_spending,
            day.shop_closing_cash, day.shop_closing_stock, day.wholesale_closing_stock,
            day.shop_sales, day.shop_cost_of_sales, day.shop_profit));
    };
    EXPECT_EQ(same_day1(endogenous.days[0]), same_day1(fixed.days[0]));
    bool changed_offer = false;
    for (std::size_t i = 0; i < endogenous.days.size(); ++i) {
        SCOPED_TRACE(i + 1);
        EXPECT_EQ(same_nonprice(endogenous.days[i]), same_nonprice(fixed.days[i]));
        EXPECT_EQ(fixed.days[i].reference_price, 8);
        changed_offer |= endogenous.days[i].reference_price != fixed.days[i].reference_price;
        const auto write = [i](const char* label, const DayObservation& day) {
            std::cout << "RETAIL_MARGIN," << label << ',' << i + 1 << ',' << day.reference_price << ','
                      << day.wholesale_price << ',' << day.before_purchase << ',' << day.resident_closing_cash << ','
                      << day.replenished << ',' << day.has_stock << ',' << day.shop_closing_stock << ','
                      << day.wholesale_closing_stock << ',' << day.spending << ',' << day.fulfilled << ','
                      << day.restock_spending << ',' << day.shop_sales << ',' << day.shop_cost_of_sales << ','
                      << day.shop_sales - day.shop_cost_of_sales << ',' << day.shop_profit << ',' << day.shop_closing_cash
                      << '\n';
        };
        write("endogenous", endogenous.days[i]);
        write("fixed", fixed.days[i]);
    }
    EXPECT_TRUE(changed_offer);
}

TEST(EwiRecoveryTest, SeparatesWholesaleChangeFromTheRetailPricingRegimeThroughTheCommittedBook) {
    for (const auto exercise : {VillageExercise::FreeMarket, VillageExercise::Control}) {
        const auto fixed = exercise == VillageExercise::Control;
        SCOPED_TRACE(fixed ? "fixed" : "endogenous");
        Result ordinary, low, flat, high;
        ASSERT_NO_FATAL_FAILURE(runCell({"wholesale-default", false, false, false, true, exercise}, ordinary));
        ASSERT_NO_FATAL_FAILURE(runCell({"wholesale-low", false, false, false, true, exercise, Money(4), true, !fixed}, low));
        ASSERT_NO_FATAL_FAILURE(runCell({"wholesale-flat", false, false, false, true, exercise, Money(5), true}, flat));
        ASSERT_NO_FATAL_FAILURE(runCell({"wholesale-high", false, false, false, true, exercise, Money(8), true}, high));
        ASSERT_EQ(ordinary.days.size(), 4U);
        ASSERT_EQ(low.days.size(), 4U);
        ASSERT_EQ(flat.days.size(), 4U);
        ASSERT_EQ(high.days.size(), 4U);
        EXPECT_EQ(ordinary.journal, flat.journal);
        EXPECT_EQ(low.before_wholesale_change, flat.before_wholesale_change);
        EXPECT_EQ(high.before_wholesale_change, flat.before_wholesale_change);
        const auto& anchor = flat.days.back();
        const auto common = [](const DayObservation& d) {
            const auto& l = d.restock_limits.value();
            return std::tie(d.reference_price, d.net_wage, d.tax, d.support, d.loan_principal, d.opening_cash,
                            d.before_purchase, d.shop_opening_cash, d.shop_opening_stock,
                            d.supplier_opening_cash, d.supplier_opening_stock, d.household_opening_stock,
                            l.handling, l.target, l.desired, d.confirmed_restock_budget, l.margin_bps);
        };
        for (const auto& entry : {std::make_pair(4, &low), std::make_pair(5, &flat), std::make_pair(8, &high)}) {
            const auto& result = *entry.second;
            for (std::size_t i = 0; i < 3; ++i) EXPECT_EQ(result.days[i].wholesale_price, 5);
            const auto& d = result.days.back();
            ASSERT_TRUE(d.restock_limits);
            ASSERT_TRUE(anchor.restock_limits);
            EXPECT_EQ(d.wholesale_price, entry.first);
            EXPECT_EQ(common(d), common(anchor));
            EXPECT_EQ(d.reference_price, fixed ? 8 : 5);
            EXPECT_EQ(d.confirmed_restock_budget, 20);
            const auto& l = *d.restock_limits;
            EXPECT_LE(l.usable_budget.value(), d.confirmed_restock_budget);
            std::cout << "WHOLESALE_FACTOR," << (fixed ? "fixed" : "endogenous") << ',' << entry.first
                      << ',' << d.reference_price << ',' << l.margin_bps << ',' << l.handling.value()
                      << ',' << l.target.value() << ',' << l.desired.value() << ',' << l.usable_budget.value()
                      << ',' << d.shop_opening_cash << ',' << d.supplier_opening_stock << ',' << d.shop_opening_stock
                      << ',' << d.before_purchase << ',' << d.replenished << ',' << d.restock_spending
                      << ',' << d.shop_sales << ',' << d.shop_cost_of_sales << ',' << d.shop_sales - d.shop_cost_of_sales
                      << ',' << d.shop_profit << ',' << d.shop_closing_cash << ',' << d.supplier_closing_cash
                      << ',' << d.shop_closing_stock << ',' << d.wholesale_closing_stock
                      << ',' << d.spending << ',' << d.resident_closing_cash << ',' << d.fulfilled
                      << ',' << d.debt_remaining << ',' << d.household_opening_stock << ',' << d.household_purchases
                      << ',' << d.household_consumption << ',' << d.household_closing_stock << '\n';
        }
    }
}

TEST(EwiRecoveryTest, SeparatesPositiveMarginFromCommittedHandlingCapacity) {
    const auto cell = [](const char* name, std::int64_t wholesale, bool suspend_owner) {
        return Cell{name, false, false, false, true, VillageExercise::Control,
                    Money(wholesale), true, false, suspend_owner};
    };
    Result margin_with_work, margin_without_work, no_margin_with_work, no_margin_without_work;
    ASSERT_NO_FATAL_FAILURE(runCell(cell("margin-work", 5, false), margin_with_work));
    ASSERT_NO_FATAL_FAILURE(runCell(cell("margin-no-work", 5, true), margin_without_work));
    ASSERT_NO_FATAL_FAILURE(runCell(cell("no-margin-work", 8, false), no_margin_with_work));
    ASSERT_NO_FATAL_FAILURE(runCell(cell("no-margin-no-work", 8, true), no_margin_without_work));

    const auto prepared_at_open = [](const DayObservation& day) {
        return std::tie(day.reference_price, day.opening_cash, day.before_purchase, day.net_wage,
                        day.tax, day.support, day.loan_principal, day.shop_opening_cash,
                        day.shop_opening_stock, day.supplier_opening_cash, day.supplier_opening_stock,
                        day.household_opening_stock, day.confirmed_restock_budget, day.funds_after_reserves);
    };
    ASSERT_EQ(margin_with_work.days.size(), 4U);
    EXPECT_EQ(margin_with_work.third_day_journal, margin_without_work.third_day_journal);
    EXPECT_EQ(no_margin_with_work.third_day_journal, no_margin_without_work.third_day_journal);
    const auto& anchor = margin_with_work.days.back();
    ASSERT_TRUE(anchor.restock_limits);
    const auto verify = [&](const char* name, const Result& result, std::int64_t wholesale, bool has_work) {
        SCOPED_TRACE(name);
        ASSERT_EQ(result.days.size(), 4U);
        EXPECT_EQ(result.before_wholesale_change, margin_with_work.before_wholesale_change);
        const auto& day = result.days.back();
        ASSERT_TRUE(day.restock_limits);
        const auto& limits = *day.restock_limits;
        EXPECT_EQ(prepared_at_open(day), prepared_at_open(anchor));
        EXPECT_EQ(day.reference_price, 8);
        EXPECT_EQ(day.wholesale_price, wholesale);
        EXPECT_EQ(day.confirmed_restock_budget, 20);
        EXPECT_EQ(day.support, 2);
        EXPECT_EQ(day.loan_principal, 3);
        EXPECT_EQ(day.debt_remaining, 3);
        EXPECT_EQ(day.shop_opening_stock, 0);
        EXPECT_GE(day.supplier_opening_stock, 1);
        EXPECT_GE(day.shop_opening_cash, wholesale);
        EXPECT_GE(day.before_purchase, day.reference_price);
        EXPECT_EQ(limits.target, Quantity(1));
        EXPECT_EQ(limits.margin_bps, anchor.restock_limits->margin_bps);
        // Liquidity is unchanged; the executable budget also reflects the policy's margin check.
        EXPECT_GE(day.funds_after_reserves, wholesale);
        EXPECT_EQ(limits.usable_budget, Money(wholesale < day.reference_price ? wholesale : 0));
        // The current policy measures markup against wholesale cost: (8 - 5) / 5 = 60%.
        EXPECT_GT(limits.margin_bps, 0);
        EXPECT_LE(limits.margin_bps, 6000);
        EXPECT_EQ(day.shop_labor_allocated, has_work ? 1 : 0);
        EXPECT_EQ(limits.handling, Quantity(has_work ? 4 : 0));
        EXPECT_EQ(limits.desired, Quantity(has_work ? 1 : 0));
        EXPECT_EQ(day.has_seller_capacity, has_work);
        EXPECT_EQ(day.shop_labor_used, (day.replenished + day.household_purchases + 3) / 4);
        if (!has_work) {
            EXPECT_EQ(day.replenished, 0);
            EXPECT_EQ(day.household_purchases, 0);
            EXPECT_EQ(day.restock_spending, 0);
        }
        std::cout << "HANDLING_MARGIN," << name << ',' << wholesale << ',' << day.reference_price << ','
                  << limits.margin_bps << ',' << day.shop_labor_allocated << ',' << day.shop_labor_used << ','
                  << limits.handling.value() << ',' << limits.target.value() << ',' << limits.desired.value()
                  << ',' << limits.usable_budget.value() << ',' << day.supplier_opening_stock
                  << ',' << day.wholesale_closing_stock << ',' << day.replenished << ',' << day.restock_spending
                  << ',' << day.shop_sales << ',' << day.shop_cost_of_sales << ',' << day.shop_closing_cash
                  << ',' << day.supplier_closing_cash << ',' << day.shop_closing_stock << ',' << day.before_purchase
                  << ',' << day.resident_closing_cash << ',' << day.household_purchases << ',' << day.fulfilled
                  << ',' << day.debt_remaining << '\n';
    };
    verify("margin-work", margin_with_work, 5, true);
    verify("margin-no-work", margin_without_work, 5, false);
    verify("no-margin-work", no_margin_with_work, 8, true);
    verify("no-margin-no-work", no_margin_without_work, 8, false);
}

TEST(EwiRecoveryTest, RejectsLocalWholesaleChangeForTheStandardVillage) {
    const auto input = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "validation/village-v1/baseline-v1.json";
    ConfiguredVillage village(loadStandardVillage(input, 42));
    const auto& f = village.fixture();
    RuntimeGoods goods(f.registry, village.goodsSetup(), f.product_labels, f.opening_cash, f.fiscal);
    Market market;
    auto day = village.prepare(1, goods);
    day.households.day = 3;
    const auto& wholesale = day.restock.wholesale.front();
    try {
        village.closeWithLocalWholesalePrice(day, goods, market, {wholesale.seller, wholesale.product, 4, Money(4)});
        FAIL() << "the standard village must reject a local wholesale price";
    } catch (const std::invalid_argument& error) {
        EXPECT_STREQ(error.what(), "local wholesale comparison does not support the standard village");
    }
}

} // namespace
} // namespace economy::circulation
