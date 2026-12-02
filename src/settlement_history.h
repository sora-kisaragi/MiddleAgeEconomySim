#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace economy {

// Settlement candidates share completed pages. Only a candidate that appends to
// a shared final page copies it, so rejecting a candidate leaves all published
// histories and their iterators unchanged.
template<class Entry>
class SettlementHistory {
public:
    class const_iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = Entry;
        using difference_type = std::ptrdiff_t;
        using pointer = const Entry*;
        using reference = const Entry&;

        const_iterator() = default;
        const_iterator(const SettlementHistory* history, std::size_t index)
            : history_(history), index_(index) {}
        reference operator*() const { return (*history_)[index_]; }
        pointer operator->() const { return std::addressof(**this); }
        const_iterator& operator++() { ++index_; return *this; }
        const_iterator& operator--() { --index_; return *this; }
        const_iterator operator++(int) { auto prior = *this; ++*this; return prior; }
        const_iterator operator--(int) { auto prior = *this; --*this; return prior; }
        friend bool operator==(const const_iterator& a, const const_iterator& b) {
            return a.history_ == b.history_ && a.index_ == b.index_;
        }
        friend bool operator!=(const const_iterator& a, const const_iterator& b) { return !(a == b); }

    private:
        const SettlementHistory* history_ = nullptr;
        std::size_t index_ = 0;
    };

    std::size_t size() const noexcept {
        return pages_.empty() ? 0 : (pages_.size() - 1) * entries_per_page + pages_.back()->size();
    }
    bool empty() const noexcept { return pages_.empty(); }
    const Entry& operator[](std::size_t index) const {
        return (*pages_[index / entries_per_page])[index % entries_per_page];
    }
    const Entry& back() const { return pages_.back()->back(); }
    Entry& mutableBack() { return writableTail().back(); }

    const_iterator begin() const { return beginFrom(0); }
    const_iterator end() const { return beginFrom(size()); }
    const_iterator beginFrom(std::size_t index) const { return {this, index}; }
    auto rbegin() const { return std::make_reverse_iterator(end()); }
    auto rend() const { return std::make_reverse_iterator(begin()); }

    void push_back(Entry value) {
        if (pages_.empty() || pages_.back()->size() == entries_per_page) {
            auto page = std::make_shared<Page>();
            page->reserve(entries_per_page);
            page->push_back(std::move(value));
            pages_.push_back(std::move(page));
            return;
        }

        writableTail().push_back(std::move(value));
    }

    std::vector<Entry> copyEntries() const {
        std::vector<Entry> result;
        result.reserve(size());
        for (const auto& page : pages_) {
            for (const auto& row : *page) result.emplace_back(row);
        }
        return result;
    }

    template<class Predicate>
    std::vector<Entry> copyRecentSuffix(Predicate include) const {
        const auto first = std::find_if_not(rbegin(), rend(), include).base();
        return std::vector<Entry>(first, end());
    }

private:
    static constexpr std::size_t entries_per_page = 64;
    using Page = std::vector<Entry>;
    std::vector<std::shared_ptr<Page>> pages_;

    Page& writableTail() {
        auto& tail = pages_.back();
        if (!tail.unique()) {
            auto copy = std::make_shared<Page>();
            copy->reserve(entries_per_page);
            for (const auto& row : *tail) copy->emplace_back(row);
            tail = std::move(copy);
        }
        return *tail;
    }
};

} // namespace economy
