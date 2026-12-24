#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lume::core::progress {
using Millis = std::int64_t;
// One tracked work item that has no fixed deadline ("how far along is this?").
// Asked in the evening: the title and the newest entry are what the calendar's
// progress list shows.
struct Item {
    std::string id, title;
    bool completed = false;
    Millis createdAt = 0, updatedAt = 0, completedAt = 0;
    // Progress entries, newest first; date is the local day "YYYY-MM-DD".
    struct Entry {
        std::string id, date, text;
    };
    std::vector<Entry> entries;
};
struct Store {
    std::vector<Item> items;
};
constexpr std::size_t MaxItems = 200;
constexpr std::size_t MaxTitleBytes = 600;
constexpr std::size_t MaxEntryBytes = 4000;
constexpr std::size_t MaxEntriesPerItem = 200;
bool ValidDate(const std::string &day) noexcept;
bool ValidId(const std::string &id) noexcept;
bool ValidItem(const Item &item) noexcept;
// JSON persistence; Encode rounds-trippable with Decode.
std::string Encode(const Store &store);
bool Decode(const std::string &text, Store &out);

// Value snapshot for the calendar: one row per item, active items first in
// most-recently-updated order, completed ones after them.
struct Row {
    std::string id, title, preview, lastDate;
    bool completed = false;
    std::size_t entryCount = 0;
};
struct Port {
    std::function<std::vector<Row>()> rows;
    std::function<void(const std::string &id)> toggle;
    std::function<void(const std::string &id)> edit;
    std::function<void()> create;
    std::function<Millis()> now;
};
} // namespace lume::core::progress
