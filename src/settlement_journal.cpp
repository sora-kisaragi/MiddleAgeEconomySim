#include "core/settlement_journal.h"

#include <array>
#include <cerrno>
#include <exception>
#include <system_error>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace economy {
namespace {

constexpr std::string_view magic = "MAES-JOURNAL\x01";
constexpr std::size_t max_body = 16 * 1024 * 1024;
constexpr std::size_t header_length = 16;

[[noreturn]] void ioError(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

int createExclusive(const std::filesystem::path& path) {
#ifdef _WIN32
    return _wopen(path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    return ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
#endif
}

void closeFile(int fd) noexcept {
#ifdef _WIN32
    _close(fd);
#else
    ::close(fd);
#endif
}

void writeAll(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
#ifdef _WIN32
        const auto count = _write(fd, bytes.data(), static_cast<unsigned>(bytes.size()));
#else
        const auto count = ::write(fd, bytes.data(), bytes.size());
#endif
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) ioError("journal write");
        if (count == 0) throw std::runtime_error("journal write made no progress");
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
}

void syncFile(int fd) {
    for (;;) {
#ifdef _WIN32
        const auto result = _commit(fd);
#else
        const auto result = ::fsync(fd);
#endif
        if (result == 0) return;
        if (errno != EINTR) ioError("journal durability sync");
    }
}

void syncDirectory(const std::filesystem::path& path) {
#ifndef _WIN32
    auto parent = path.parent_path();
    if (parent.empty()) parent = ".";
    const int fd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) ioError("journal directory open");
    try {
        syncFile(fd);
    } catch (...) {
        closeFile(fd);
        throw;
    }
    closeFile(fd);
#else
    (void)path;
#endif
}

std::uint32_t crc32(std::string_view bytes) {
    std::uint32_t crc = 0xffffffffU;
    for (auto ch : bytes) {
        crc ^= static_cast<unsigned char>(ch);
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
        }
    }
    return ~crc;
}

void appendLittle(std::string& bytes, std::uint64_t value, unsigned size) {
    for (unsigned i = 0; i < size; ++i) bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xffU));
}

std::uint64_t readLittle(std::string_view bytes) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
    }
    return value;
}

bool knownKind(std::uint64_t value) noexcept {
    return value >= static_cast<unsigned>(JournalKind::Opening) &&
           value <= static_cast<unsigned>(JournalKind::DayCommitted);
}

} // namespace

SettlementJournal::SettlementJournal(const std::filesystem::path& path, JournalFaultProbe probe)
    : probe_(std::move(probe)) {
    fd_ = createExclusive(path);
    if (fd_ < 0) ioError("journal exclusive creation");
    try {
        writeAll(fd_, magic);
        syncFile(fd_);
        syncDirectory(path);
    } catch (...) {
        closeFile(fd_);
        throw;
    }
}

SettlementJournal::~SettlementJournal() { closeFile(fd_); }

void SettlementJournal::publicationBoundary(JournalStage stage) {
    if (stopped_) throw std::runtime_error("journal writer is stopped; inspect the journal to recover");
    try {
        if (probe_) probe_(stage);
    } catch (...) {
        stopped_ = true;
        if (stage == JournalStage::BeforeStatePublish || stage == JournalStage::AfterStatePublish) {
            std::throw_with_nested(JournalOutcomeUnknown("result unknown at durable state publication"));
        }
        throw;
    }
}

void SettlementJournal::append(JournalKind kind, std::string_view payload) {
    if ((kind == JournalKind::Opening) != (next_event_ == 1)) {
        throw std::invalid_argument("journal needs exactly one opening record, first");
    }
    if (payload.size() > max_body - 9 || !knownKind(static_cast<unsigned>(kind)) ||
        next_event_ > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument("journal frame exceeds contract");
    }
    std::string body;
    body.reserve(9 + payload.size());
    appendLittle(body, next_event_, 8);
    body.push_back(static_cast<char>(kind));
    body.append(payload);
    std::string header;
    appendLittle(header, body.size(), 8);
    appendLittle(header, crc32(body), 4);
    appendLittle(header, crc32(header), 4);
    bool body_emitted = false;
    try {
        publicationBoundary(JournalStage::BeforeWrite);
        writeAll(fd_, header);
        publicationBoundary(JournalStage::AfterFrameHeader);
        writeAll(fd_, body);
        body_emitted = true;
        publicationBoundary(JournalStage::BeforeSync);
        syncFile(fd_);
        publicationBoundary(JournalStage::AfterSync);
        ++next_event_;
    } catch (...) {
        stopped_ = true;
        if (body_emitted) {
            std::throw_with_nested(JournalOutcomeUnknown("complete journal write has an unknown outcome"));
        }
        throw;
    }
}

JournalReader::JournalReader(const std::filesystem::path& path) : stream_(path, std::ios::binary) {
    std::string prefix(magic.size(), '\0');
    if (!stream_.read(prefix.data(), prefix.size()) || prefix != magic) {
        throw std::runtime_error("invalid or incomplete journal signature");
    }
}

std::optional<JournalRecord> JournalReader::next() {
    if (ended_) return {};
    std::array<char, header_length> storage{};
    stream_.read(storage.data(), storage.size());
    if (stream_.bad()) throw std::runtime_error("journal header read failed");
    if (stream_.gcount() != static_cast<std::streamsize>(header_length)) {
        ended_ = true;
        partial_tail_ = stream_.gcount() != 0;
        return {};
    }
    const std::string_view header(storage.data(), storage.size());
    if (readLittle(header.substr(12, 4)) != crc32(header.substr(0, 12))) {
        throw std::runtime_error("journal frame header checksum mismatch");
    }
    const auto length = readLittle(header.substr(0, 8));
    if (length < 9 || length > max_body) throw std::runtime_error("invalid journal frame length");
    std::string body(static_cast<std::size_t>(length), '\0');
    stream_.read(body.data(), body.size());
    if (stream_.bad()) throw std::runtime_error("journal body read failed");
    if (stream_.gcount() != static_cast<std::streamsize>(body.size())) {
        ended_ = true;
        partial_tail_ = true;
        return {};
    }
    if (readLittle(header.substr(8, 4)) != crc32(body)) {
        throw std::runtime_error("journal frame body checksum mismatch");
    }
    const auto event = readLittle(std::string_view(body).substr(0, 8));
    const auto kind = static_cast<unsigned char>(body[8]);
    if (event != next_event_ || !knownKind(kind)) throw std::runtime_error("invalid journal event order or kind");
    ++next_event_;
    return JournalRecord{JournalEventId(event), static_cast<JournalKind>(kind), body.substr(9)};
}

} // namespace economy
