#include "system/run_report.h"

#include "core/canonical_integer.h"
#include "core/settlement_journal.h"
#include "journal_wire.h"
#include "run_output_files.h"
#include "strict_json.h"

#include <algorithm>
#include <locale>
#include <set>
#include <sstream>

namespace economy {
namespace {

using strict_json::Value;
constexpr std::size_t json_limit = 16 * 1024 * 1024;
constexpr std::size_t csv_limit = 64 * 1024 * 1024;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string html(std::string_view text) {
    std::string result;
    for (char c : text) {
        switch (c) {
            case '&': result += "&amp;"; break;
            case '<': result += "&lt;"; break;
            case '>': result += "&gt;"; break;
            case '"': result += "&quot;"; break;
            case '\'': result += "&#39;"; break;
            default: result += c; break;
        }
    }
    return result;
}

Value readJson(const std::filesystem::path& path) {
    return strict_json::parse(run_files::readText(path, json_limit), json_limit);
}

std::uint64_t count(const Value& object, const char* field) {
    return static_cast<std::uint64_t>(parseCanonicalNonnegative(object.get(field).text()));
}

std::optional<std::uint64_t> nullableDay(const Value& object, const char* field) {
    const auto& value = object.get(field);
    if (value.isNull()) return {};
    return static_cast<std::uint64_t>(parseCanonicalPositive(value.text()));
}

bool hexDigest(const std::string& digest) {
    return digest.size() == 64 && std::all_of(digest.begin(), digest.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

struct Days {
    std::uint64_t committed = 0;
    std::optional<std::uint64_t> open;
};

Days scanJournal(const std::filesystem::path& file, const std::string& scenario, Money initial_cash) {
    JournalReader reader(file);
    const auto opening = reader.next();
    require(opening && opening->kind == JournalKind::Opening, "missing journal opening");
    journal_wire::Reader opening_payload(opening->payload);
    require(opening_payload.get<std::string>() == scenario, "journal belongs to a different scenario");
    Days result;
    while (const auto record = reader.next()) {
        switch (record->kind) {
            case JournalKind::Opening:
                throw std::runtime_error("more than one journal opening");
            case JournalKind::DayStarted: {
                journal_wire::Reader payload(record->payload);
                const auto day = payload.get<std::uint64_t>();
                payload.get<std::uint64_t>(); // opening state version
                payload.end();
                require(!result.open && day == result.committed + 1, "journal day start is out of order");
                result.open = day;
                break;
            }
            case JournalKind::DayCommitted: {
                journal_wire::Reader payload(record->payload);
                const auto day = payload.get<std::uint64_t>();
                payload.get<std::uint64_t>(); // day-end state version
                require(payload.get<Money>() == initial_cash, "journal cash differs from initial allocation");
                require(result.open == day, "journal day commit has no matching start");
                result.committed = day;
                result.open.reset();
                break;
            }
            case JournalKind::Command:
            case JournalKind::Quote:
            case JournalKind::Decision:
                require(result.open.has_value(), "journal event outside an open day");
                break;
        }
    }
    return result;
}

std::set<std::string> requiredFiles(std::uint64_t exported, bool journal) {
    std::set<std::string> result{"config.json"};
    if (journal) result.insert("journal.bin");
    for (std::uint64_t day = 1; day <= exported; ++day) {
        for (const auto* name : {"actors.csv", "inventory.csv", "sectors.csv", "day.json"}) {
            result.insert("day-" + std::to_string(day) + "/" + name);
        }
    }
    return result;
}

using FileIndex = std::map<std::string, std::string>;

FileIndex validateIndex(const Value& manifest, const std::filesystem::path& root, std::uint64_t exported,
                        bool needs_journal) {
    FileIndex index;
    for (const auto& row : manifest.get("files").as<Value::List>()) {
        const auto& name = row.get("path").text();
        const auto& digest = row.get("sha256").text();
        require(hexDigest(digest) && index.emplace(name, digest).second, "invalid or duplicate file hash");
    }
    require(!needs_journal || index.count("journal.bin"), "missing journal hash");
    const auto expected = requiredFiles(exported, index.count("journal.bin") != 0);
    require(index.size() == expected.size(), "unexpected count of published files");
    for (const auto& name : expected) {
        auto entry = index.find(name);
        require(entry != index.end(), "missing archived file: " + name);
        const auto path = root / name;
        require(std::filesystem::is_directory(std::filesystem::symlink_status(path.parent_path())) &&
                std::filesystem::is_regular_file(std::filesystem::symlink_status(path)),
                "archived file is missing or linked: " + name);
        if (name == "journal.bin") {
            require(run_files::fileHash(path) == entry->second, "journal hash differs");
        }
    }
    return index;
}

std::string checkedText(const std::filesystem::path& root, const FileIndex& index,
                        const std::string& name, std::size_t limit) {
    auto text = run_files::readText(root / name, limit);
    require(run_files::textHash(text) == index.at(name), "archived file hash differs: " + name);
    return text;
}

std::vector<std::string> cells(const std::string& line) {
    std::vector<std::string> result;
    std::size_t begin = 0;
    for (;;) {
        const auto end = line.find(',', begin);
        result.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) return result;
        begin = end + 1;
    }
}

template<class Visitor>
std::size_t visitCsv(const std::filesystem::path& root, const FileIndex& index, const std::string& name,
                     const std::string& run, std::uint64_t day, std::size_t columns, Visitor visit) {
    std::istringstream stream(checkedText(root, index, name, csv_limit));
    std::string line;
    require(static_cast<bool>(std::getline(stream, line)), "missing CSV header");
    const auto header = cells(line);
    require(header.size() == columns && header[0] == "run_id" && header[1] == "day", "wrong CSV format");
    std::size_t count_rows = 0;
    const auto day_text = std::to_string(day);
    while (std::getline(stream, line)) {
        const auto row = cells(line);
        require(row.size() == columns && row[0] == run && row[1] == day_text,
                "different run, day or CSV format: " + name);
        visit(row);
        ++count_rows;
    }
    return count_rows;
}

struct DaySummary {
    std::uint64_t day;
    std::int64_t cash;
    std::int64_t food_total;
    std::int64_t food_required;
    std::size_t shortage_persons;
    std::optional<bool> impaired;
    std::int64_t shortage_units = 0;
    std::size_t decisions = 0;
};

DaySummary collectDay(const std::filesystem::path& root, const FileIndex& index,
                      const std::string& run, std::uint64_t day, std::size_t actors,
                      std::size_t products, Money initial_cash) {
    const auto folder = "day-" + std::to_string(day) + "/";
    const auto metadata = strict_json::parse(checkedText(root, index, folder + "day.json", json_limit), json_limit);
    require(metadata.get("schema").text() == "maes.day.v1" && metadata.get("run_id").text() == run &&
            count(metadata, "day") == day, "different run, day or day.json format");
    const auto cash = parseCanonicalNonnegative(metadata.get("cash").text());
    require(cash == initial_cash.value(), "saved closing cash differs from initial allocation");
    for (const auto* field : {"cash_residual", "inventory_residual", "debt_residual"}) {
        require(count(metadata, field) == 0, "nonzero conservation residual");
    }
    DaySummary summary{day, cash, 0, 0, 0, {}};
    std::int64_t csv_cash = 0;
    std::set<ActorId> seen;
    const auto actor_rows = visitCsv(root, index, folder + "actors.csv", run, day, 21, [&](const auto& row) {
        require(seen.insert(parseCanonicalId<ActorTag>(row[2])).second, "duplicate daily actor");
        csv_cash = checkedAdd(csv_cash, parseCanonicalNonnegative(row[5]));
        if (row[4] == "person") {
            const auto need = parseCanonicalPositive(row[16]);
            const auto fulfilled = parseCanonicalNonnegative(row[17]);
            const auto shortage = parseCanonicalNonnegative(row[18]);
            require(checkedAdd(fulfilled, shortage) == need, "inconsistent food fulfillment");
            summary.food_total = checkedAdd(summary.food_total, fulfilled);
            summary.food_required = checkedAdd(summary.food_required, need);
            if (shortage) ++summary.shortage_persons;
        }
    });
    require(actor_rows == actors && csv_cash == cash, "actor count or cash differs from saved daily data");
    const auto& fields = metadata.as<Value::Object>();
    const auto economy = fields.find("economy");
    if (economy != fields.end()) {
        const auto& detail = economy->second;
        summary.impaired = detail.get("impaired").as<bool>();
        require(*summary.impaired == (count(detail, "below_half_streak") >= 14), "invalid village condition summary");
        for (const auto& shortfall : detail.get("shortfalls").as<Value::List>()) {
            summary.shortage_units = checkedAdd(summary.shortage_units,
                parseCanonicalPositive(shortfall.get("food").text()));
        }
        require(summary.shortage_units == summary.food_required - summary.food_total, "food causes do not reconcile");
    }
    const auto decisions = fields.find("decisions");
    if (decisions != fields.end()) summary.decisions = decisions->second.as<Value::List>().size();

    const auto inventory = visitCsv(root, index, folder + "inventory.csv", run, day, 6,
                                    [](const auto&) {});
    require(inventory == actors * products, "inventory row count differs from configuration");
    require(visitCsv(root, index, folder + "sectors.csv", run, day, 11, [](const auto&) {}) > 0, "missing sector data");
    return summary;
}

std::string render(const std::string& run, const Value& config, const std::string& simulation,
                   const std::string& export_status, const std::string& exit_reason,
                   std::uint64_t committed, std::uint64_t exported,
                   const std::vector<DaySummary>& summaries) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "<!doctype html>\n<html lang=\"ja\"><meta charset=\"utf-8\">\n"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<title>中世経済シミュレーター 実行レポート</title>\n"
           "<style>body{font:1rem system-ui,sans-serif;max-width:64rem;margin:2rem auto;padding:0 1rem}"
           "table{width:100%;border-collapse:collapse}th,td{text-align:right;padding:.5rem;"
           "border-bottom:1px solid #ccc}th{background:#f2f2f2}</style>\n"
           "<main><h1>中世経済シミュレーター 実行レポート</h1>\n";
    out << "<p>実行ID <code>" << html(run) << "</code> ／ シナリオ "
        << html(config.get("scenario").text()) << "</p>\n";
    out << "<p data-simulation-status=\"" << simulation << "\" data-export-status=\"" << export_status
        << "\">計算状態 ";
    if (simulation == "complete") out << "完了";
    else if (simulation == "partial") out << "途中終了";
    else if (simulation == "unknown") out << "終了時点で成否未確認";
    else out << "終了前に失敗";
    out << " ／ 元データ出力 " << (export_status == "complete" ? "成功" : "失敗") << "</p>\n";
    out << "<p>計算の終了理由 " << html(exit_reason) << "</p>\n";
    out << "<p>確認できた確定日 " << committed << "日 ／ このレポートの収録 "
        << exported << "日</p>\n";
    if (simulation != "complete" || exported != committed) out << "<p>保存済みの確定日分だけを表示しています。</p>\n";
    out << "<p>コード版 <code>" << html(config.get("code_revision").text()) << "</code> ／ seed "
        << html(config.get("seed").text()) << "</p>\n";
    out << "<table><thead><tr><th>日</th><th>総現金</th><th>食料充足 / 必要</th><th>不足した人数</th></tr></thead><tbody>\n";
    for (const auto& row : summaries) {
        out << "<tr><th scope=\"row\">" << row.day << "</th><td>" << row.cash << "</td><td>"
            << row.food_total << " / " << row.food_required << "</td><td>" << row.shortage_persons << "</td></tr>\n";
    }
    out << "</tbody></table>";
    if (std::any_of(summaries.begin(), summaries.end(), [](const DaySummary& row) { return row.impaired.has_value(); })) {
        out << "\n<h2>村の機能と判断の記録</h2>\n"
               "<table><thead><tr><th>日</th><th>機能不全</th><th>不足換算量</th><th>確定した判断結果</th></tr></thead><tbody>\n";
        for (const auto& row : summaries) {
            if (!row.impaired) continue;
            out << "<tr><th scope=\"row\">" << row.day << "</th><td>" << (*row.impaired ? "発生" : "なし")
                << "</td><td>" << row.shortage_units << "</td><td>" << row.decisions << "</td></tr>\n";
        }
        out << "</tbody></table>\n";
    }
    out << "</main></html>\n";
    return out.str();
}

} // namespace

ReportResult regenerateReport(const std::filesystem::path& root, std::optional<std::filesystem::path> output) {
    const auto manifest = readJson(root / "manifest.json");
    require(manifest.get("schema").text() == "maes.run.v1", "unsupported manifest schema");
    const auto& run = manifest.get("run_id").text();
    const auto declared = count(manifest, "last_committed_day");
    const auto exported = count(manifest, "last_exported_day");
    const auto partial_day = nullableDay(manifest, "incomplete_day");
    const auto& simulation = manifest.get("simulation_status").text();
    const auto& export_status = manifest.get("output_status").text();
    const auto& exit_reason = manifest.get("exit_reason").text();
    require(!exit_reason.empty(), "missing simulation exit reason");
    const auto valid_id_char = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
    };
    require(!run.empty() && run.size() <= 64 && std::all_of(run.begin(), run.end(), valid_id_char) &&
            exported <= declared && declared <= 10000, "invalid run metadata");
    require(simulation == "complete" || simulation == "partial" ||
            simulation == "failed" || simulation == "unknown", "unknown simulation status");
    require(export_status == "complete" || export_status == "failed", "unknown data output status");
    const bool journal_exists = std::filesystem::is_regular_file(std::filesystem::symlink_status(root / "journal.bin"));
    const auto index = validateIndex(manifest, root, exported, declared > 0 || partial_day.has_value() || journal_exists);
    const auto config = strict_json::parse(checkedText(root, index, "config.json", json_limit), json_limit);
    require(config.get("schema").text() == "maes.config.v1" && config.get("run_id").text() == run,
            "different run or unsupported configuration schema");
    const auto planned = count(config, "planned_days");
    require(planned > 0 && planned <= 10000 && declared <= planned, "invalid planned day count");
    require(simulation != "complete" || (declared == planned && !partial_day), "inconsistent complete run");
    require(simulation != "partial" || (declared && declared < planned), "inconsistent partial run");
    require(simulation != "failed" || declared == 0, "inconsistent failed run");
    require(export_status != "complete" || exported == declared, "inconsistent complete output");
    require(!partial_day || *partial_day == declared + 1, "inconsistent incomplete day");

    const auto& actor_config = config.get("actors").as<Value::List>();
    Money initial_cash(0);
    for (const auto& row : actor_config) initial_cash = initial_cash.add(parseCanonicalMoney(row.get("cash").text()));
    const auto days = journal_exists
        ? scanJournal(root / "journal.bin", config.get("scenario").text(), initial_cash) : Days{};
    require(days.committed >= exported && days.committed <= planned, "saved files do not match the journal");
    if (simulation != "unknown") {
        require(days.committed == declared && days.open == partial_day, "manifest differs from confirmed journal days");
    }
    const auto actors = actor_config.size();
    const auto products = config.get("products").as<Value::List>().size();
    require(actors && products && products <= std::numeric_limits<std::size_t>::max() / actors,
            "invalid actor or product count");
    std::vector<DaySummary> summaries;
    summaries.reserve(static_cast<std::size_t>(exported));
    for (std::uint64_t day = 1; day <= exported; ++day) {
        summaries.push_back(collectDay(root, index, run, day, actors, products, initial_cash));
    }
    ReportResult result{simulation, exit_reason, days.committed, exported, output.value_or(root / "report.html")};
    try {
        const auto body = render(run, config, simulation, export_status, exit_reason, days.committed, exported, summaries);
        run_files::saveNewFile(result.saved_path, body);
    } catch (const std::exception& error) {
        throw ReportPublicationError(std::move(result), error.what());
    }
    return result;
}

} // namespace economy
