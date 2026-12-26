#include "circulation/standard_fixture.h"
#include "strict_json.h"

#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <iterator>

namespace economy::circulation {
namespace {

using strict_json::Value;

std::int64_t number(const Value& object, const char* key) {
    return parseCanonicalNonnegative(object.get(key).text());
}

std::int64_t positive(const Value& object, const char* key) {
    return parseCanonicalPositive(object.get(key).text());
}

void requireFields(const Value& input, std::initializer_list<const char*> fields) {
    const auto& values = input.as<Value::Object>();
    for (const auto* key : fields) input.get(key);
    if (values.size() != fields.size()) throw std::invalid_argument("unrecognized standard village configuration field");
}

std::string personKey(std::size_t index) {
    std::string digits = std::to_string(index + 1);
    return "a-person-" + std::string(3 - digits.size(), '0') + digits;
}

struct Role {
    std::string name;
    std::int64_t businesses;
    std::int64_t workers;
    std::int64_t batches;
    std::int64_t max_slots;
    Money wage;
    std::int64_t stock_days;
    Quantity demand;
    Money quote;
    bool replace_tools;
};

std::vector<Role> readRoles(const Value& root, bool explicit_tools) {
    const auto& list = root.get("roles").as<Value::List>();
    const std::vector<std::pair<std::string, std::int64_t>> expected{
        {"farm", 4}, {"forest", 2}, {"bakery", 2}, {"tools", 2}, {"shop", 2}};
    if (list.size() != expected.size()) throw std::invalid_argument("standard village needs five production and retail roles");
    std::vector<Role> result;
    std::int64_t count = 0;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& value = list[i];
        if (explicit_tools) requireFields(value, {"role", "businesses", "initial_workers", "batches",
            "max_slots", "wage", "stock_days", "forecast", "quote", "replace_tools"});
        const auto& name = value.get("role").text();
        const auto businesses = positive(value, "businesses");
        const auto workers = positive(value, "initial_workers");
        if (expected[i] != std::make_pair(name, businesses) || workers < businesses) {
            throw std::invalid_argument("standard village role set or employment placement is incomplete");
        }
        const auto quote = positive(value, "quote");
        if (quote > std::numeric_limits<int>::max()) throw std::invalid_argument("reference price exceeds the market display");
        count = checkedAdd(count, workers);
        result.push_back({name, businesses, workers, positive(value, "batches"), positive(value, "max_slots"),
            Money(positive(value, "wage")), number(value, "stock_days"), Quantity(positive(value, "forecast")),
            Money(quote), explicit_tools ? value.get("replace_tools").as<bool>() : name == "bakery"});
        if (name == "shop" && result.back().replace_tools) {
            throw std::invalid_argument("retail cannot schedule production tools");
        }
    }
    if (count != 100) throw std::invalid_argument("opening job placement must cover exactly one hundred people");
    return result;
}

std::string inputHash(const std::string& bytes) {
    const auto hash = sha256(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    std::ostringstream output;
    output << std::hex << std::setfill('0');
    for (const auto byte : hash) output << std::setw(2) << static_cast<unsigned>(byte);
    return output.str();
}

struct OpeningCompany {
    std::string key;
    const Role* role;
};

} // namespace

StandardVillageInput loadStandardVillage(const std::filesystem::path& path, std::uint64_t seed,
                                         std::vector<PersonalityDraw>* personality_draws) try {
    constexpr std::size_t limit = 65536;
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::invalid_argument("cannot open standard village configuration");
    std::string bytes(limit + 1, '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(input.gcount()));
    if (bytes.size() > limit || input.bad()) throw std::invalid_argument("cannot read bounded standard village configuration");
    const auto root = strict_json::parse(bytes, limit);
    const auto& schema = root.get("schema").text();
    const bool targeted_support = schema == "maes.village-candidate.v5" || schema == "maes.village-baseline.v1";
    const bool support_topup = schema == "maes.village-candidate.v4" || targeted_support;
    const bool explicit_tools = schema == "maes.village-candidate.v3" || support_topup;
    if ((schema != "maes.village-candidate.v1" && schema != "maes.village-candidate.v2" && !explicit_tools) ||
        positive(root, "population") != 100) {
        throw std::invalid_argument("unsupported standard village configuration");
    }
    const auto roles = readRoles(root, explicit_tools);
    const auto& cash = root.get("opening_cash");
    const auto& tool_input = root.get("tools");
    const auto& household = root.get("life");
    const auto& fiscal = root.get("fiscal");
    const auto& loan = root.get("loan");
    const auto& market = root.get("market");
    if (explicit_tools) {
        requireFields(root, {"schema", "population", "opening_cash", "life", "tools", "fiscal", "loan", "market", "roles"});
        requireFields(cash, {"person", "business", "government", "lender"});
        requireFields(household, {"need", "labor_base", "labor_min", "opening_food", "wheat_value", "bread_value"});
        requireFields(tool_input, {"durability", "wear", "ready_day", "acquisition_delay", "units_per_producer", "opening_book"});
        if (targeted_support) {
            requireFields(fiscal, {"income_tax_bps", "daily_budget", "daily_support_per_person", "daily_support_topup_count",
                                   "first_support_recipient"});
        } else if (support_topup) {
            requireFields(fiscal, {"income_tax_bps", "daily_budget", "daily_support_per_person", "daily_support_topup_count"});
        } else {
            requireFields(fiscal, {"income_tax_bps", "daily_budget", "daily_support_per_person"});
        }
        requireFields(loan, {"term_basis_points", "grace_days", "maximum_principal"});
        requireFields(market, {"merchant_units_per_labor", "minimum_retail_price", "maximum_retail_price",
            "merchant_margin_min_bps", "merchant_margin_max_bps", "inventory_days_min", "inventory_days_max",
            "price_change_min_bps", "price_change_max_bps", "per_actor_order_limit", "meal_search_limit", "employment_search_limit"});
    }
    const auto max_orders = positive(market, "per_actor_order_limit");
    const auto max_meals = positive(market, "meal_search_limit");
    const auto job_search = schema == "maes.village-candidate.v1" ? max_orders : positive(market, "employment_search_limit");
    const auto minimum_retail = Money(positive(market, "minimum_retail_price"));
    const auto maximum_retail = Money(positive(market, "maximum_retail_price"));
    const auto tax_bps = number(fiscal, "income_tax_bps");
    const auto tools_per_producer = number(tool_input, "units_per_producer");
    const auto topup = support_topup ? number(fiscal, "daily_support_topup_count") : 0;
    const auto first_recipient = targeted_support ? positive(fiscal, "first_support_recipient") : 1;
    if (minimum_retail.value() > maximum_retail.value() || maximum_retail.value() > std::numeric_limits<int>::max() ||
        tax_bps > 10000 || first_recipient > 100 || topup > 101 - first_recipient || max_orders > 256 ||
        max_meals > 4096 || job_search > 4096 || tools_per_producer > 20) {
        throw std::invalid_argument("invalid standard village fiscal, market or tool limits");
    }
    StandardVillagePolicy policy{{}, {}, {}, number(fiscal, "daily_budget"),
        Money(number(fiscal, "daily_support_per_person")), static_cast<std::size_t>(topup),
        static_cast<std::uint64_t>(first_recipient), number(loan, "term_basis_points"),
        number(loan, "grace_days"), Money(positive(loan, "maximum_principal")), minimum_retail, maximum_retail,
        {{number(market, "inventory_days_min"), number(market, "inventory_days_max")},
         {number(market, "merchant_margin_min_bps"), number(market, "merchant_margin_max_bps")},
         {number(market, "price_change_min_bps"), number(market, "price_change_max_bps")}},
        static_cast<std::size_t>(max_orders), static_cast<std::size_t>(job_search), static_cast<std::size_t>(max_meals), inputHash(bytes)};

    validateMerchantPreferenceRanges(policy.merchant_preferences);
    checkedAdd(10000, policy.merchant_preferences.margin_bps.maximum);
    checkedMultiply(roles.back().demand.value(), policy.merchant_preferences.inventory_days.maximum);
    std::vector<ActorSpec> specs{{"government", "政府", ActorKind::Government}, {"lender", "金貸", ActorKind::Lender}};
    for (std::size_t index = 0; index < 100; ++index) {
        specs.emplace_back(personKey(index), "住民" + std::to_string(index + 1), ActorKind::Person);
    }
    std::vector<OpeningCompany> companies;
    for (const auto& role : roles) {
        for (std::int64_t index = 0; index < role.businesses; ++index) {
            const auto key = "b-" + role.name + "-" + std::to_string(index + 1);
            specs.emplace_back(key, role.name + " " + std::to_string(index + 1), ActorKind::Business,
                personKey(companies.size()), role.name == "shop");
            companies.push_back({key, &role});
        }
    }
    auto registry = ActorRegistry::fromSpecs(specs, seed, personality_draws);
    auto labels = bindProductIds({{"wheat", "小麦"}, {"wood", "木材"}, {"bread", "パン"}, {"tools", "道具"}});
    const Products products{labels.at("小麦"), labels.at("木材"), labels.at("パン"), labels.at("道具")};
    const Tools tools{positive(tool_input, "durability"), positive(tool_input, "wear"),
        positive(tool_input, "ready_day"), positive(tool_input, "acquisition_delay")};
    const Life life{positive(household, "need"), positive(household, "labor_base"), positive(household, "labor_min")};
    const auto opening_food = positive(household, "opening_food");
    if (opening_food != life.need) throw std::invalid_argument("standard initial household fulfillment must be complete");
    const auto support_cost = policy.household_support.multiply(101 - first_recipient).add(Money(topup));
    if (explicit_tools && (life.need != 2 || policy.government_budget < support_cost.value())) {
        throw std::invalid_argument("standard baseline need or scheduled household support violates its budget");
    }
    Settings settings{products, tools, schema_v1, coefficients_v1, seed,
        {{products.wheat, positive(household, "wheat_value")}, {products.bread, positive(household, "bread_value")}},
        {}, {}, {}, {}, {}};
    settings.recipes = {
        {"grain", {{}, products.wheat, 2, 2, 1}},
        {"wood", {{}, products.wood, 2, 2, 1}},
        {"bread", {{{products.wheat, 2}, {products.wood, 1}}, products.bread, 2, 2, 1}},
        {"tool", {{{products.wood, 2}}, products.tools, 1, 2, 1}}};
    std::map<AccountId, Money> opening;
    const auto allocate = [&](ActorId actor, Money amount) { opening.emplace(registry.accountFor(actor).id, amount); };
    for (std::size_t index = 0; index < 100; ++index) {
        const auto person = registry.actorByKey(personKey(index)).id;
        settings.life.emplace(person, life);
        settings.day_zero.emplace(person, DayZero{opening_food, 0, 0});
        allocate(person, Money(number(cash, "person")));
    }
    allocate(registry.institution(ActorKind::Government), Money(number(cash, "government")));
    allocate(registry.institution(ActorKind::Lender), Money(number(cash, "lender")));
    std::map<std::string, FixtureQuote> quotes;
    std::size_t worker_index = 0;
    std::uint64_t tool_id = 0;
    std::map<std::string, std::int64_t> workers_assigned;
    for (const auto& company : companies) {
        const auto& role = *company.role;
        const auto business = registry.actorByKey(company.key).id;
        const auto local_index = workers_assigned[role.name]++;
        const auto workers = role.workers / role.businesses + (local_index < role.workers % role.businesses ? 1 : 0);
        for (std::int64_t index = 0; index < workers; ++index) {
            const auto person = registry.actorByKey(personKey(worker_index++)).id;
            policy.opening_jobs[person].insert(business);
        }
        policy.opening_demand.emplace(business, role.demand);
        allocate(business, Money(number(cash, "business")));
        if (role.name == "shop") {
            if (role.quote.value() < minimum_retail.value() || role.quote.value() > maximum_retail.value()) {
                throw std::invalid_argument("retail opening quote is outside its published bounds");
            }
            settings.merchants.emplace(business, Merchant{positive(market, "merchant_units_per_labor"),
                role.wage.value(), role.max_slots});
            quotes.emplace(company.key, FixtureQuote{business, products.bread, TradeChannel::Retail,
                role.quote, registry.storeFor(business)});
            continue;
        }
        const std::string recipe = role.name == "farm" ? "grain" : role.name == "forest" ? "wood" :
            role.name == "bakery" ? "bread" : "tool";
        const auto& production = settings.recipes.at(recipe);
        Producer profile{recipe, role.batches, role.wage.value(), role.max_slots, role.stock_days, {}};
        for (const auto& [item, units] : production.inputs) profile.procurement[item] = {ProcurementRoute::Producer};
        if (role.replace_tools) profile.procurement[products.tools] = {ProcurementRoute::Producer};
        settings.producers.emplace(business, std::move(profile));
        const auto channel = recipe == "bread" ? TradeChannel::Wholesale : TradeChannel::ProducerInput;
        quotes.emplace(company.key, FixtureQuote{business, production.output, channel, role.quote, {}});
        for (std::int64_t index = 0; index < tools_per_producer; ++index) {
            policy.opening_tools.push_back({ToolId(++tool_id), business, products.tools, Quantity(tools.durability),
                Quantity(tools.durability), Money(number(tool_input, "opening_book")), ToolState::Stored});
        }
    }
    Money total(0);
    for (const auto& [account, balance] : opening) total = total.add(balance);
    auto verified = validateSettings(registry, settings);
    return {{std::move(registry), std::move(verified), FiscalSetup{tax_bps}, std::move(labels), std::move(opening),
        std::move(quotes), {}, {}, {}, total}, std::move(policy)};
} catch (const std::overflow_error& error) {
    throw std::invalid_argument(error.what());
}

} // namespace economy::circulation
