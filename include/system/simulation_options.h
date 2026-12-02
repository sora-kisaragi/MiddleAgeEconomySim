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
    int days = 5;
    bool help = false;
};

SimulationOptions parseSimulationOptions(const std::vector<std::string>& arguments);
