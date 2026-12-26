#include "system/simulation_options.h"
#include "circulation/standard_experiment.h"
#include <charconv>
#include <stdexcept>

SimulationOptions parseSimulationOptions(const std::vector<std::string>& arguments) {
    SimulationOptions options;
    bool days_selected = false;
    bool scenario_selected = false;
    for (size_t index = 0; index < arguments.size(); ++index) {
        const auto& argument = arguments[index];
        if (argument == "--help") {
            options.help = true;
        } else if (argument == "--inspect-personality") {
            options.inspect_personality = true;
        } else if (argument == "--stop-on-impairment") {
            options.stop_on_impairment = true;
        } else if (argument == "--days" || argument == "--scenario" || argument == "--csv" ||
                   argument == "--timeline" || argument == "--journal" ||
                   argument == "--recover-journal" || argument == "--run-dir" ||
                   argument == "--regenerate-report" || argument == "--report-out" ||
                   argument == "--village-config" || argument == "--seed" || argument == "--village-condition") {
            if (++index == arguments.size()) throw std::invalid_argument("Option requires a value");
            const auto& value = arguments[index];
            if (argument == "--days") {
                days_selected = true;
                const auto result = std::from_chars(value.data(), value.data() + value.size(), options.days);
                if (result.ec != std::errc() || result.ptr != value.data() + value.size() ||
                    options.days < 1 || options.days > 10000) {
                    throw std::invalid_argument("Days must be an integer from 1 to 10000");
                }
            } else if (argument == "--seed") {
                std::uint64_t seed = 0;
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), seed);
                if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size()) {
                    throw std::invalid_argument("Seed must be an unsigned 64-bit integer");
                }
                options.seed = seed;
            } else if (argument == "--village-condition") {
                economy::circulation::villageCondition(value);
                if (!options.village_condition.empty()) throw std::invalid_argument("repeated village condition");
                options.village_condition = value;
            } else if (argument == "--village-config") {
                if (value.empty()) throw std::invalid_argument("Village configuration path cannot be empty");
                options.village_config = value;
            } else if (argument == "--regenerate-report" || argument == "--report-out") {
                if (value.empty()) throw std::invalid_argument("Report path must not be empty");
                if (argument == "--regenerate-report") options.report_directory = value;
                else options.report_output = value;
            } else if (argument == "--run-dir") {
                if (value.empty()) throw std::invalid_argument("Run directory must not be empty");
                options.run_directory = value;
            } else if (argument == "--journal" || argument == "--recover-journal") {
                if (value.empty()) throw std::invalid_argument("Journal path must not be empty");
                if (argument == "--journal") options.journal_path = value;
                else options.recovery_path = value;
            } else if (argument == "--timeline") {
                if (value.empty()) throw std::invalid_argument("Timeline path must not be empty");
                options.timeline_path = value;
            } else if (argument == "--csv") {
                if (value.empty()) throw std::invalid_argument("CSV path must not be empty");
                options.csv_path = value;
            } else {
                if (value != "demo" && value != "balanced" && value != "shortage" && value != "oversupply" &&
                    value != "village-fixture" && value != "village-shortage" &&
                                         value != "village-control" && value != "village-wheat-shock" && value != "village-standard") {
                    throw std::invalid_argument("Unknown economic scenario");
                }
                options.scenario = value;
                scenario_selected = true;
            }
        } else {
            throw std::invalid_argument("Unknown option: " + argument);
        }
    }
    if (options.scenario == "village-standard") {
        if (options.village_config.empty() || !options.seed) {
            throw std::invalid_argument("The standard village requires a configuration and an explicit seed");
        }
    } else if (!options.village_config.empty() || options.seed || !options.village_condition.empty()) {
        throw std::invalid_argument("Village configuration, seed and condition belong to the standard village");
    }
    if (options.inspect_personality &&
        (options.scenario != "village-standard" || days_selected || options.stop_on_impairment ||
         !options.village_condition.empty() || !options.csv_path.empty() || !options.timeline_path.empty() ||
         !options.journal_path.empty() || !options.recovery_path.empty() || !options.run_directory.empty() ||
         !options.report_directory.empty() || !options.report_output.empty())) {
        throw std::invalid_argument("--inspect-personality accepts only village-standard, configuration and seed");
    }
    if (!options.recovery_path.empty() && (!options.journal_path.empty() || !options.csv_path.empty() ||
                                           !options.timeline_path.empty() || days_selected || options.stop_on_impairment)) {
        throw std::invalid_argument("Journal recovery does not run days or open output files");
    }
    if (!options.run_directory.empty() && (!options.journal_path.empty() || !options.recovery_path.empty() ||
                                            !options.timeline_path.empty() || !options.csv_path.empty())) {
        throw std::invalid_argument("Run directory manages its own journal and CSV files");
    }
    if (!options.report_output.empty() && options.report_directory.empty()) {
        throw std::invalid_argument("--report-out needs --regenerate-report");
    }
    if (!options.report_directory.empty() && (days_selected || scenario_selected || options.stop_on_impairment || !options.csv_path.empty() ||
        !options.timeline_path.empty() || !options.journal_path.empty() || !options.recovery_path.empty() ||
        !options.run_directory.empty())) {
        throw std::invalid_argument("Report regeneration accepts only an input run and an output path");
    }
    return options;
}
