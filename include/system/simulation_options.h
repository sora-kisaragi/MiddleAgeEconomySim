#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct SimulationOptions {
    std::string scenario = "demo";
    std::string village_condition;
    std::string csv_path;
    std::string timeline_path;
    std::string journal_path;
    std::string recovery_path;
    std::string run_directory;
    std::string report_directory;
    std::string report_output;
    std::string village_config;
    std::optional<std::uint64_t> seed;
    int days = 5;
    bool help = false;
    bool stop_on_impairment = false;
    bool inspect_personality = false;
};

SimulationOptions parseSimulationOptions(const std::vector<std::string>& arguments);
