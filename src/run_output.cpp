#include "system/run_output.h"
#include "run_output_files.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>

#ifndef ECONOMY_BUILD_REVISION
#define ECONOMY_BUILD_REVISION "unknown"
#endif

namespace economy {
namespace {

std::string jsonString(std::string_view value) {
    const char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (unsigned char ch : value) {
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch < 0x20) {
            out += "\\u00";
            out.push_back(hex[ch >> 4]);
            out.push_back(hex[ch & 15]);
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    out.push_back('"');
    return out;
}

template<class T>
std::string decimal(T value) { return jsonString(std::to_string(value)); }

const char* kindName(ActorKind kind) {
    switch (kind) {
        case ActorKind::Person: return "person";
        case ActorKind::Business: return "business";
        case ActorKind::Government: return "government";
        case ActorKind::Lender: return "lender";
    }
    throw std::invalid_argument("unknown actor kind");
}

struct ActorRow {
    Money wages{0}, distributions{0}, tax{0}, principal{0}, interest{0}, claim_principal{0}, claim_interest{0};
    Quantity consumed{0};
    std::vector<std::int64_t> profit_terms, operating_terms;
    std::int64_t profit() const { return exactSignedSum(profit_terms); }
    std::int64_t operatingCash() const { return exactSignedSum(operating_terms); }
};

struct SectorRow {
    Money cash{0}, wages{0}, distributions{0}, tax{0}, principal{0}, interest{0};
    std::vector<std::int64_t> profit_terms, operating_terms;
};

struct TradeTotals {
    Quantity units{0};
    Money value{0};
};

} // namespace

RunOutput::RunOutput(std::filesystem::path directory, std::string scenario, int planned_days)
    : directory_(std::move(directory)), scenario_(std::move(scenario)),
      run_id_(directory_.filename().string()), planned_days_(planned_days) {
    const auto accepted = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
    };
    if (run_id_.empty() || run_id_.size() > 64 || !std::all_of(run_id_.begin(), run_id_.end(), accepted)) {
        throw std::invalid_argument("run directory needs an ID of 1..64 letters, digits, hyphens or underscores");
    }
    if (!std::filesystem::create_directory(directory_)) {
        throw std::runtime_error("run directory already exists: " + directory_.string());
    }
}

void RunOutput::writeOpening(const ActorRegistry& registry, const std::map<std::string, ProductId>& products,
                             const std::map<AccountId, Money>& cash, const GoodsSetup& goods,
                             const std::vector<Person>& people, const std::vector<Business>& businesses,
                             std::int64_t tax_bps, std::uint64_t seed, const std::string& config_hash,
                             const std::string& condition) {
    try {
        labels_ = products;
        food_units_ = goods.food_units;
        std::ostringstream json;
        json << "{\"schema\":\"maes.config.v1\",\"run_id\":" << jsonString(run_id_)
             << ",\"scenario\":" << jsonString(scenario_) << ",\"planned_days\":" << decimal(planned_days_)
             << ",\"code_revision\":" << jsonString(ECONOMY_BUILD_REVISION)
             << ",\"seed\":" << decimal(seed) << ",\"rng_version\":\"personality-sha256-v1\""
             << ",\"tax_bps\":" << decimal(tax_bps)
             << ",\"units\":{\"money\":\"coin\",\"food\":\"food_unit\",\"quantity\":\"item\",\"labor\":\"slot\"}";
        if (!config_hash.empty()) json << ",\"source_config_sha256\":" << jsonString(config_hash);
        if (!condition.empty()) json << ",\"condition\":" << jsonString(condition);
        json << ",\"actors\":[";
        bool first = true;
        for (std::uint64_t n = 1; n <= registry.actorCount(); ++n) {
            const auto& actor = registry.actor(ActorId(n));
            if (!first) json << ',';
            first = false;
            json << "{\"actor_id\":" << decimal(n) << ",\"account_id\":" << decimal(actor.account_id.value())
                 << ",\"key\":" << jsonString(actor.key) << ",\"kind\":" << jsonString(kindName(actor.kind))
                 << ",\"owner\":" << (actor.owner_person_id ? decimal(actor.owner_person_id->value()) : "null")
                 << ",\"cash\":" << decimal(cash.count(actor.account_id) ? cash.at(actor.account_id).value() : 0);
            const auto person = std::find_if(people.begin(), people.end(), [&](const auto& row) { return row.id == actor.id; });
            if (person != people.end()) {
                json << ",\"initial_labor\":" << decimal(person->labor_capacity)
                     << ",\"daily_wage\":" << decimal(person->daily_income)
                     << ",\"initial_satisfaction\":" << decimal(person->satisfaction);
            }
            const auto business = std::find_if(businesses.begin(), businesses.end(), [&](const auto& row) { return row.id == actor.id; });
            if (business != businesses.end()) {
                json << ",\"product_id\":" << decimal(products.at(business->product).value())
                     << ",\"primary_output\":" << decimal(business->daily_production)
                     << ",\"initial_price\":" << decimal(business->price);
            }
            json << '}';
        }
        json << "],\"products\":[";
        first = true;
        for (const auto& [label, product] : products) {
            if (!first) json << ',';
            first = false;
            json << "{\"product_id\":" << decimal(product.value()) << ",\"label\":" << jsonString(label)
                 << ",\"food_units\":" << decimal(food_units_.count(product) ? food_units_.at(product).value() : 0) << '}';
        }
        json << "],\"initial_inventory\":[";
        first = true;
        for (const auto& [key, quantity] : goods.balances) {
            if (!first) json << ',';
            first = false;
            json << "{\"actor_id\":" << decimal(key.first.value()) << ",\"product_id\":" << decimal(key.second.value())
                 << ",\"quantity\":" << decimal(quantity.value())
                 << ",\"book_value\":" << decimal(goods.book_values.count(key) ? goods.book_values.at(key).value() : 0)
                 << '}';
        }
        json << "],\"initial_tools\":[";
        first = true;
        for (const auto& tool : goods.tools) {
            if (!first) json << ',';
            first = false;
            json << "{\"tool_id\":" << decimal(tool.id.value()) << ",\"owner\":" << decimal(tool.owner.value())
                 << ",\"product_id\":" << decimal(tool.product.value())
                 << ",\"initial_durability\":" << decimal(tool.initial_durability.value())
                 << ",\"remaining_durability\":" << decimal(tool.remaining_durability.value())
                 << ",\"book_value\":" << decimal(tool.book_value.value())
                 << ",\"state\":" << decimal(static_cast<int>(tool.state)) << '}';
        }
        json << "]}\n";
        run_files::saveNewFile(directory_ / "config.json", json.str());
        files_.insert("config.json");
    } catch (...) {
        output_failed_ = true;
        throw;
    }
}

void RunOutput::started(std::uint64_t day) {
    if (open_ || day != committed_ + 1) throw std::logic_error("run output days are out of order");
    open_ = day;
}

void RunOutput::writeCommitted(std::uint64_t day, const ActorRegistry& registry, const RuntimeGoods& goods,
                               const CommittedDayData& day_data) {
    if (!open_ || *open_ != day) throw std::logic_error("run output has no matching open day");
    committed_ = day;
    open_.reset();
    try {
        if (!goods.audit()) throw std::logic_error("committed asset totals do not balance");
        std::map<ActorId, ActorRow> actor_rows;
        for (std::uint64_t n = 1; n <= registry.actorCount(); ++n) actor_rows.emplace(ActorId(n), ActorRow{});
        for (const auto& record : goods.incomeHistory()) {
            if (record.time.day != day) continue;
            auto& row = actor_rows.at(record.recipient);
            if (record.kind == IncomeKind::Wage) row.wages = row.wages.add(record.gross);
            else row.distributions = row.distributions.add(record.gross);
            row.tax = row.tax.add(record.tax);
        }
        for (const auto& record : goods.accountingHistory()) {
            if (record.time.day != day) continue;
            auto& row = actor_rows.at(record.actor);
            row.profit_terms.push_back(record.profit_delta);
            row.operating_terms.push_back(record.operating_cash_delta);
        }
        for (const auto& entry : goods.history()) {
            if (entry.time.day != day || entry.kind != GoodsEntryKind::Consumption ||
                registry.actor(entry.actor_id).kind != ActorKind::Person) continue;
            const auto conversion = food_units_.find(entry.product_id);
            if (conversion != food_units_.end()) {
                auto& row = actor_rows.at(entry.actor_id);
                row.consumed = row.consumed.add(entry.quantity.multiply(conversion->second.value()));
            }
        }
        for (const auto& loan : goods.loans()) {
            if (!(loan.principal.add(loan.principal_repaid).add(loan.principal_written_off) == loan.original_principal) ||
                !(loan.accrued_interest.add(loan.interest_repaid).add(loan.interest_written_off) == loan.total_interest_accrued)) {
                throw std::logic_error("outstanding debt does not match the contractual flow");
            }
            auto& borrower = actor_rows.at(loan.borrower);
            borrower.principal = borrower.principal.add(loan.principal);
            borrower.interest = borrower.interest.add(loan.accrued_interest);
            auto& lender = actor_rows.at(loan.lender);
            lender.claim_principal = lender.claim_principal.add(loan.principal);
            lender.claim_interest = lender.claim_interest.add(loan.accrued_interest);
        }

        std::ostringstream actors, inventory, sectors, prices;
        for (auto* stream : {&actors, &inventory, &sectors, &prices}) stream->imbue(std::locale::classic());
        actors << "run_id,day,actor_id,account_id,kind,cash,wage_gross,distribution_gross,income_tax,"
                  "profit,operating_cash,debt_principal,debt_interest,claim_principal,claim_interest,food_consumed,"
                  "food_need,food_fulfilled,food_shortage,next_labor,satisfaction\n";
        inventory << "run_id,day,actor_id,product_id,quantity,book_value\n";
        sectors << "run_id,day,kind,cash,wage_gross,distribution_gross,income_tax,profit,operating_cash,debt_principal,debt_interest\n";
        const auto prefix = run_id_ + "," + std::to_string(day) + ",";
        Money total_cash(0), debt_principal(0), debt_interest(0), claim_principal(0), claim_interest(0);
        std::map<std::string, SectorRow> by_sector;
        for (const auto& [id, row] : actor_rows) {
            const auto& actor = registry.actor(id);
            const auto kind = kindName(actor.kind);
            const Money cash(goods.cash(id));
            const auto profit = row.profit();
            const auto operating = row.operatingCash();
            total_cash = total_cash.add(cash);
            debt_principal = debt_principal.add(row.principal);
            debt_interest = debt_interest.add(row.interest);
            claim_principal = claim_principal.add(row.claim_principal);
            claim_interest = claim_interest.add(row.claim_interest);
            actors << prefix << id.value() << ',' << actor.account_id.value() << ',' << kind << ',' << cash.value()
                   << ',' << row.wages.value() << ',' << row.distributions.value() << ',' << row.tax.value()
                   << ',' << profit << ',' << operating << ',' << row.principal.value() << ',' << row.interest.value()
                   << ',' << row.claim_principal.value() << ',' << row.claim_interest.value();
            if (actor.kind == ActorKind::Person) {
                const auto actual = day_data.life.find(id);
                const auto need = actual == day_data.life.end() ? 1 : actual->second.need.value();
                const auto fulfilled = std::min(need, row.consumed.value());
                if (actual != day_data.life.end() &&
                    (!(actual->second.consumed == row.consumed) || actual->second.fulfilled.value() != fulfilled)) {
                    throw std::logic_error("reported household food does not reconcile");
                }
                actors << ',' << row.consumed.value() << ',' << need << ',' << fulfilled << ',' << need - fulfilled << ','
                       << day_data.next_labor_capacity.at(id).value() << ',' << day_data.satisfaction.at(id);
            } else {
                actors << ",,,,,,";
            }
            actors << '\n';
            for (const auto& [label, product] : labels_) {
                inventory << prefix << id.value() << ',' << product.value() << ',' << goods.balance(id, label)
                          << ',' << goods.inventoryBookValue(id, label).value() << '\n';
            }
            auto& sector = by_sector[kind];
            sector.cash = sector.cash.add(cash);
            sector.wages = sector.wages.add(row.wages);
            sector.distributions = sector.distributions.add(row.distributions);
            sector.tax = sector.tax.add(row.tax);
            sector.principal = sector.principal.add(row.principal);
            sector.interest = sector.interest.add(row.interest);
            sector.profit_terms.push_back(profit);
            sector.operating_terms.push_back(operating);
        }
        if (total_cash.value() != goods.initialCash() || !(debt_principal == claim_principal) ||
            !(debt_interest == claim_interest)) {
            throw std::logic_error("cash or claims do not reconcile");
        }
        for (const auto& [kind, sector] : by_sector) {
            sectors << prefix << kind << ',' << sector.cash.value() << ',' << sector.wages.value() << ','
                    << sector.distributions.value() << ',' << sector.tax.value() << ','
                    << exactSignedSum(sector.profit_terms) << ',' << exactSignedSum(sector.operating_terms) << ','
                    << sector.principal.value() << ',' << sector.interest.value() << '\n';
        }
        std::map<ProductId, TradeTotals> totals;
        for (const auto& trade : goods.trades()) {
            if (trade.time.day != day) continue;
            auto& row = totals[trade.product];
            row.units = row.units.add(trade.quantity);
            row.value = row.value.add(trade.amount);
        }
        prices << "{\"schema\":\"maes.day.v1\",\"run_id\":" << jsonString(run_id_) << ",\"day\":" << decimal(day)
               << ",\"cash\":" << decimal(total_cash.value())
               << ",\"cash_residual\":\"0\",\"inventory_residual\":\"0\",\"debt_residual\":\"0\",\"products\":[";
        bool first = true;
        for (const auto& [label, product] : labels_) {
            (void)label;
            if (!first) prices << ',';
            first = false;
            const auto& row = totals[product];
            prices << "{\"product_id\":" << decimal(product.value()) << ",\"next_reference_price\":"
                   << decimal(day_data.reference_prices.at(product).value()) << ",\"executed_price\":";
            if (row.units.value() == 0) prices << "null";
            else prices << "{\"amount\":" << decimal(row.value.value()) << ",\"units\":" << decimal(row.units.value()) << '}';
            prices << '}';
        }
        prices << ']';
        if (day_data.economy) {
            const auto& economy = *day_data.economy;
            constexpr const char* shortfall_names[] = {"CONSUMPTION_CHOICE", "CASH_SHORTAGE", "NO_SELLER",
                "SEARCH_LIMIT", "POLICY_CHOICE", "IDLE_SELLER", "HANDLING_LIMIT", "STOCK_SHORTAGE"};
            constexpr const char* operating_names[] = {"PLAN", "DEMAND", "CASH", "MATERIALS", "LABOR", "CAPACITY", "STOCK"};
            prices << ",\"economy\":{\"below_half_streak\":" << decimal(economy.below_half_streak)
                   << ",\"impaired\":" << (economy.village_impaired ? "true" : "false")
                   << ",\"shortfalls\":[";
            first = true;
            for (const auto& [id, reasons] : economy.shortfalls) {
                for (const auto& [reason, amount] : reasons) {
                    if (!first) prices << ',';
                    first = false;
                    prices << "{\"actor_id\":" << decimal(id.value()) << ",\"reason\":"
                           << jsonString(shortfall_names[static_cast<std::size_t>(reason)])
                           << ",\"food\":" << decimal(amount.value()) << '}';
                }
            }
            prices << "],\"operations\":[";
            first = true;
            for (const auto& [id, operation] : economy.operations) {
                if (!first) prices << ',';
                first = false;
                prices << "{\"actor_id\":" << decimal(id.value()) << ",\"active\":"
                       << (operation.active ? "true" : "false") << ",\"reason\":"
                       << jsonString(operating_names[static_cast<std::size_t>(operation.reason)])
                       << ",\"activity\":" << decimal(operation.activity.value())
                       << ",\"below_target\":" << decimal(operation.below_target.value())
                       << ",\"days_in_state\":" << decimal(operation.days_in_state)
                       << ",\"transition\":" << (!operation.resumed ? "null" : *operation.resumed ? "\"RESUMED\"" : "\"WENT_IDLE\"") << '}';
            }
            prices << "]}";
        }
        if (day_data.village) {
            prices << ",\"next_day\":{\"effective_day\":" << decimal(day_data.village->effective_day)
                   << ",\"prices\":[";
            first = true;
            for (const auto& row : day_data.village->prices) {
                if (!first) prices << ',';
                first = false;
                prices << "{\"seller\":" << decimal(row.seller.value()) << ",\"product_id\":" << decimal(row.product.value())
                       << ",\"channel\":" << decimal(static_cast<unsigned>(row.channel))
                       << ",\"price\":" << decimal(row.price.value()) << '}';
            }
            prices << "],\"plans\":[";
            first = true;
            for (const auto& [id, plan] : day_data.village->plans) {
                if (!first) prices << ',';
                first = false;
                prices << "{\"actor_id\":" << decimal(id.value()) << ",\"recipe\":" << jsonString(plan.recipe)
                       << ",\"version\":" << decimal(plan.version)
                       << ",\"target_batches\":" << decimal(plan.target_batches.value())
                       << ",\"planned_batches\":" << decimal(plan.planned_batches.value())
                       << ",\"wages\":" << decimal(plan.wages.value()) << ",\"materials\":" << decimal(plan.materials.value())
                       << ",\"tools\":" << decimal(plan.tools.value()) << ",\"purchases\":" << decimal(plan.purchases.value())
                       << ",\"reserve\":" << decimal(plan.reserve.value()) << '}';
            }
            prices << "],\"shops\":[";
            first = true;
            for (const auto& [id, shop] : day_data.village->shops) {
                if (!first) prices << ',';
                first = false;
                prices << "{\"actor_id\":" << decimal(id.value()) << ",\"product_id\":" << decimal(shop.product.value())
                       << ",\"target_stock\":" << decimal(shop.target_stock.value())
                       << ",\"labor_slots\":" << decimal(shop.labor_slots.value())
                       << ",\"wages\":" << decimal(shop.wage_budget.value())
                       << ",\"stock_budget\":" << decimal(shop.stock_budget.value())
                       << ",\"reserve\":" << decimal(shop.reserve.value()) << '}';
            }
            prices << "]},\"decisions\":[";
            first = true;
            for (const auto& trace : goods.ledger().committedDecisionDay(day)) {
                if (trace.kind == DecisionTraceKind::Choice) continue;
                if (!first) prices << ',';
                first = false;
                prices << "{\"actor_id\":" << decimal(trace.actor.value()) << ",\"phase\":" << decimal(trace.time.phase)
                       << ",\"sequence\":" << decimal(trace.time.sequence_in_day) << ",\"decision_id\":"
                       << jsonString(trace.decision_id) << ",\"input_hash\":" << jsonString(trace.input_hash)
                       << ",\"candidate\":" << jsonString(trace.candidate_id) << ",\"outcome\":" << jsonString(trace.outcome)
                       << ",\"reason\":" << jsonString(trace.reason) << ",\"command_id\":";
                if (trace.command) prices << decimal(trace.command->value());
                else prices << "null";
                prices << '}';
            }
            prices << ']';
        }
        prices << "}\n";
        const std::string day_folder = "day-" + std::to_string(day);
        const auto staging = directory_ / (day_folder + ".part");
        const auto destination = directory_ / day_folder;
        if (std::filesystem::exists(destination) || !std::filesystem::create_directory(staging)) {
            throw std::runtime_error("day output staging path already exists: " + staging.string());
        }
        const std::map<std::string, std::string> contents{
            {"actors.csv", actors.str()}, {"inventory.csv", inventory.str()},
            {"sectors.csv", sectors.str()}, {"day.json", prices.str()}};
        for (const auto& [name, body] : contents) run_files::saveNewFile(staging / name, body);
        std::filesystem::rename(staging, destination);
        for (const auto& entry : contents) files_.insert(day_folder + "/" + entry.first);
        exported_ = day;
    } catch (...) {
        output_failed_ = true;
        throw;
    }
}

void RunOutput::finish(const std::string& reason, bool outcome_uncertain) {
    if (finished_) return;
    if (std::filesystem::exists(journalPath())) files_.insert("journal.bin");
    const char* simulation_status = outcome_uncertain ? "unknown" :
        (committed_ == static_cast<std::uint64_t>(planned_days_) ? "complete" : (committed_ ? "partial" : "failed"));
    std::ostringstream json;
    json << "{\"schema\":\"maes.run.v1\",\"run_id\":" << jsonString(run_id_)
         << ",\"last_committed_day\":" << decimal(committed_) << ",\"last_exported_day\":" << decimal(exported_)
         << ",\"incomplete_day\":" << (open_ ? decimal(*open_) : "null")
         << ",\"simulation_status\":" << jsonString(simulation_status)
         << ",\"output_status\":" << jsonString(output_failed_ ? "failed" : "complete")
         << ",\"exit_reason\":" << jsonString(reason.empty() ? "finished" : reason)
         << ",\"files\":[";
    bool first = true;
    for (const auto& relative : files_) {
        if (!first) json << ',';
        first = false;
        json << "{\"path\":" << jsonString(relative) << ",\"sha256\":" << jsonString(run_files::fileHash(directory_ / relative)) << '}';
    }
    json << "]}\n";
    run_files::saveNewFile(directory_ / "manifest.json", json.str());
    finished_ = true;
}

} // namespace economy
