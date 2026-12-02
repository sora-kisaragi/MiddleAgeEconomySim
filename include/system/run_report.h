#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace economy {

struct ReportResult {
    std::string simulation_status;
    std::string exit_reason;
    std::uint64_t committed_days;
    std::uint64_t included_days;
    std::filesystem::path saved_path;
};

// Archives may be valid even when publishing their report fails.
class ReportPublicationError : public std::runtime_error {
public:
    ReportPublicationError(ReportResult archive, const std::string& reason)
        : std::runtime_error(reason), archive_(std::move(archive)) {}

    const ReportResult& archive() const noexcept { return archive_; }

private:
    ReportResult archive_;
};

// Reads and verifies saved run data. This API has no simulation or RNG entry.
ReportResult regenerateReport(const std::filesystem::path& run_directory,
                              std::optional<std::filesystem::path> output = std::nullopt);

} // namespace economy
