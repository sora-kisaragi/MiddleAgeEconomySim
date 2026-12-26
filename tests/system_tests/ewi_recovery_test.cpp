#include "circulation/configured_village.h"

#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <iterator>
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
};

struct Result {
    std::string first_day_journal;
    std::string journal;
    std::vector<DayObservation> days;
};

std::string readJournal(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void runCell(const Cell& cell, Result& result) {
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

    for (std::uint64_t day = 1; day <= 4; ++day) {
        SCOPED_TRACE(testing::Message() << cell.name << " day " << day);
        const bool suppress_supply = day == 2 && cell.disrupt_supply;
        const bool suppress_wage = (day == 2 && cell.disrupt_wage) || (day >= 3 && cell.keep_wage_disrupted);
        const bool financing = day == 4 && !cell.keep_wage_disrupted;
        const auto prior_accounts = goods->accounting(shop);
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
        employment.businesses.emplace(shop, EmploymentTarget{Quantity(1), Quantity(1), Quantity(1), Money(2), Money(0)});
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
        village.close(stages, *goods, market);
        goods->commitDay(day);

        ASSERT_EQ(goods->ledger().lastCommittedDay(), day);
        ASSERT_TRUE(goods->audit());
        EXPECT_EQ(goods->totalCash(), fixture.cash_total.value());
        if (day == 1) {
            result.first_day_journal = readJournal(path);
            ASSERT_FALSE(result.first_day_journal.empty());
        }
        std::int64_t gross = 0, tax = 0, wage_net = 0, support = 0, principal = 0;
        const auto& ledger = goods->ledger();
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
        EXPECT_EQ(goods->loans().size(), financing ? 1U : 0U);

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
        ASSERT_EQ(restocked != stages.restock.results.end(), !suppress_supply);
        if (restocked != stages.restock.results.end()) {
            const auto row = restocked->second.secured.find(bread);
            EXPECT_EQ(row == restocked->second.secured.end() ? 0 : row->second.value(), acquired);
            EXPECT_EQ(restocked->second.spending.value(), wholesale_cost);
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
        std::int64_t book_sold = 0;
        for (const auto& row : goods->costHistory()) {
            if (row.time.day == day && row.actor == shop && row.product == bread && row.kind == CostEntryKind::Sale) {
                book_sold += row.cost.value();
            }
        }
        EXPECT_EQ(shop_sales, spending);
        EXPECT_EQ(cost_of_sales, book_sold);
        const auto& bought = stages.households.purchases.at(resident);
        EXPECT_EQ(bought.spending.value(), spending);
        const auto meal = ledger.lastCommittedLife(resident);
        ASSERT_TRUE(meal);
        EXPECT_EQ(meal->need, Quantity(2));
        EXPECT_EQ(meal->fulfilled, bought.secured);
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
        EXPECT_TRUE(budget.has_seller_capacity);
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
        result.days.push_back({price, household_cash, budget.opening_cash.value(), acquired, budget.has_stock,
                               spending, meal->fulfilled.value(), wholesale_price, wage_net, tax, support, principal,
                               goods->cash(resident), wholesale_cost, goods->cash(shop), goods->balance(shop, "パン"),
                               goods->balance(supplier, "パン"), shop_sales, cost_of_sales,
                               accounts.profit - prior_accounts.profit});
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

} // namespace
} // namespace economy::circulation
