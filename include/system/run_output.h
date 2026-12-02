#pragma once

#include "system/simulation.h"

#include <filesystem>

namespace economy {

class RunOutput {
public:
    RunOutput(std::filesystem::path directory, std::string scenario, int planned_days);

    const std::filesystem::path& directory() const noexcept { return directory_; }
    std::filesystem::path journalPath() const { return directory_ / "journal.bin"; }

    void writeOpening(const ActorRegistry& registry, const std::map<std::string, ProductId>& products,
                      const std::map<AccountId, Money>& cash, const GoodsSetup& goods,
                      const std::vector<Person>& people, const std::vector<Business>& businesses,
                      std::int64_t tax_bps, std::uint64_t seed = 0, const std::string& config_hash = {},
                      const std::string& condition = {});
    void started(std::uint64_t day);
    void writeCommitted(std::uint64_t day, const ActorRegistry& registry, const RuntimeGoods& goods,
                        const CommittedDayData& day_data);
    void finish(const std::string& reason = {}, bool outcome_uncertain = false);
    bool outputFailed() const noexcept { return output_failed_; }

private:
    std::filesystem::path directory_;
    std::string scenario_;
    std::string run_id_;
    int planned_days_;
    std::uint64_t committed_ = 0;
    std::uint64_t exported_ = 0;
    std::optional<std::uint64_t> open_;
    std::map<std::string, ProductId> labels_;
    std::map<ProductId, Quantity> food_units_;
    std::set<std::string> files_;
    bool output_failed_ = false;
    bool finished_ = false;
};

} // namespace economy
