#pragma once

#include "agent/personality.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string_view>

namespace economy::run_files {

inline void saveNewFile(const std::filesystem::path& target, const std::string& contents) {
    auto temporary = target;
    temporary += ".part";
    if (std::filesystem::exists(std::filesystem::symlink_status(target)) ||
        !std::filesystem::create_directory(temporary)) {
        throw std::runtime_error("output path already exists: " + target.string());
    }
    const auto staged = temporary / "data";
    const auto cleanup = [&]() noexcept {
        std::error_code ignored;
        std::filesystem::remove(staged, ignored);
        std::filesystem::remove(temporary, ignored);
    };
    try {
        std::ofstream out(staged, std::ios::binary);
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        out.close();
        if (!out) throw std::runtime_error("cannot write output: " + target.string());
        // The link publishes the complete file and fails if another process
        // has already claimed the destination. Source and target share a parent filesystem.
        std::filesystem::create_hard_link(staged, target);
    } catch (...) {
        cleanup();
        throw;
    }
    cleanup();
}

inline std::string hashHex(const std::vector<std::uint8_t>& bytes) {
    const auto hash = sha256(bytes);
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (auto part : hash) out << std::setw(2) << static_cast<unsigned>(part);
    return out.str();
}

inline std::string fileHash(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot hash output: " + path.string());
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    if (in.bad()) throw std::runtime_error("cannot read output: " + path.string());
    return hashHex(bytes);
}

inline std::string textHash(std::string_view text) {
    return hashHex(std::vector<std::uint8_t>(text.begin(), text.end()));
}

inline std::string readText(const std::filesystem::path& path, std::size_t max_bytes) {
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path)) ||
        std::filesystem::file_size(path) > max_bytes) {
        throw std::runtime_error("invalid run data file: " + path.string());
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read run data: " + path.string());
    std::string text((std::istreambuf_iterator<char>(in)), {});
    if (in.bad() || text.size() > max_bytes) throw std::runtime_error("unreadable or oversized run data");
    return text;
}

} // namespace economy::run_files
