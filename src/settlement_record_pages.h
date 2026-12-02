#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace economy {

template<class Key>
struct SettlementIdPage {
    std::uint64_t operator()(const Key& key) const noexcept { return (key.value() - 1) / 128; }
};

struct SettlementDatePage {
    template<class Key>
    std::uint64_t operator()(const Key& key) const noexcept { return std::get<0>(key); }
};

// Keys are ordered by page and never removed from the permanent index.
// Candidates copy only a page they update. The published index remains readable
// across rejected commands and the journal's fault probes.
template<class Key, class Record, class PageIndex = SettlementIdPage<Key>>
class SettlementRecordPages {
public:
    using Page = std::map<Key, Record>;

    const Record* find(Key key) const {
        const auto group = pages_.find(PageIndex{}(key));
        if (group == pages_.end()) return nullptr;
        const auto found = group->second->find(key);
        return found == group->second->end() ? nullptr : std::addressof(found->second);
    }

    const Record& at(Key key) const {
        const auto* record = find(key);
        if (!record) throw std::out_of_range("unregistered settlement record");
        return *record;
    }

    Record& edit(Key key) {
        auto& page = pages_.at(PageIndex{}(key));
        if (page.unique()) return page->at(key);
        auto copy = std::make_shared<Page>(*page);
        auto& record = copy->at(key);
        page = std::move(copy);
        return record;
    }

    void emplace(Key key, Record record) {
        const auto ordinal = PageIndex{}(key);
        const auto group = pages_.find(ordinal);
        if (group == pages_.end()) {
            auto page = std::make_shared<Page>();
            page->emplace(key, std::move(record));
            pages_.emplace(ordinal, std::move(page));
        } else if (group->second.unique()) {
            group->second->emplace(key, std::move(record));
        } else {
            auto copy = std::make_shared<Page>(*group->second);
            copy->emplace(key, std::move(record));
            group->second = std::move(copy);
        }
    }

    const Page& page(std::uint64_t ordinal) const {
        static const Page empty;
        const auto found = pages_.find(ordinal);
        return found == pages_.end() ? empty : *found->second;
    }

    const auto& pages() const noexcept { return pages_; }

private:
    std::map<std::uint64_t, std::shared_ptr<Page>> pages_;
};

} // namespace economy
