#pragma once
#include <string>
#include <vector>

struct SimulationOptions {
    std::string scenario = "demo";
    std::string csv_path;
    std::string timeline_path;
    std::string journal_path;
    std::string recovery_path;
    std::string run_directory;
    std::string report_directory;
    std::string report_output;
    int days = 5;
    bool help = false;
    bool stop_on_impairment = false;
};

SimulationOptions parseSimulationOptions(const std::vector<std::string>& arguments);
