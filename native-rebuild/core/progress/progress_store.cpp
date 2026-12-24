#include "core/progress/progress_store.h"
#include "vendor/nlohmann/json.hpp"
#include <cstdio>
#include <cstring>

namespace lume::core::progress {
namespace {
using Json = nlohmann::json;
bool ValidUtf8(const std::string &text) noexcept {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        std::size_t extra = 0;
        if (c < 0x80) extra = 0;
        else if ((c & 0xE0) == 0xC0 && c >= 0xC2) extra = 1;
        else if ((c & 0xF0) == 0xE0) extra = 2;
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) extra = 3;
        else return false;
        if (i + extra >= text.size()) return false;
        for (std::size_t k = 1; k <= extra; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        i += extra + 1;
    }
    return true;
}
std::string Lower(std::string text) {
    for (char &c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}
long long Read(const Json &j, const char *key) {
    if (!j.contains(key) || !j[key].is_number_integer()) return 0;
    const auto value = j[key].get<long long>();
    return value < 0 ? 0 : value;
}
} // namespace

bool ValidDate(const std::string &day) noexcept {
    if (day.size() != 10 || day[4] != '-' || day[7] != '-') return false;
    for (std::size_t i = 0; i < day.size(); ++i)
        if (i != 4 && i != 7 && (day[i] < '0' || day[i] > '9')) return false;
    const int year = std::stoi(day.substr(0, 4)), month = std::stoi(day.substr(5, 2)), date = std::stoi(day.substr(8, 2));
    if (year < 1 || month < 1 || month > 12 || date < 1) return false;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return date <= (month == 2 && leap ? 29 : days[month - 1]);
}
bool ValidId(const std::string &id) noexcept {
    if (id.empty() || id.size() > 64) return false;
    for (const char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}
bool ValidItem(const Item &item) noexcept {
    if (!ValidId(item.id) || item.title.size() > MaxTitleBytes || !ValidUtf8(item.title)) return false;
    if (item.entries.size() > MaxEntriesPerItem) return false;
    for (const auto &entry : item.entries)
        if (!ValidId(entry.id) || !ValidDate(entry.date) || entry.text.size() > MaxEntryBytes || !ValidUtf8(entry.text))
            return false;
    return true;
}
std::string Encode(const Store &store) {
    Json root{{"version", 1}, {"items", Json::array()}};
    for (const auto &item : store.items) {
        Json entries = Json::array();
        for (const auto &entry : item.entries)
            entries.push_back({{"id", entry.id}, {"date", entry.date}, {"text", entry.text}});
        root["items"].push_back({{"id", item.id}, {"title", item.title}, {"completed", item.completed},
                                 {"createdAt", item.createdAt}, {"updatedAt", item.updatedAt},
                                 {"completedAt", item.completedAt}, {"entries", std::move(entries)}});
    }
    return root.dump(-1, ' ', true);
}
bool Decode(const std::string &text, Store &out) {
    out = {};
    try {
        const auto root = Json::parse(text);
        if (!root.is_object() || root.value("version", 0) != 1 || !root.contains("items") || !root["items"].is_array())
            return false;
        for (const auto &node : root["items"]) {
            if (!node.is_object()) return false;
            Item item;
            item.id = node.value("id", std::string{});
            item.title = node.value("title", std::string{});
            item.completed = node.value("completed", false);
            item.createdAt = Read(node, "createdAt");
            item.updatedAt = Read(node, "updatedAt");
            item.completedAt = Read(node, "completedAt");
            if (node.contains("entries")) {
                if (!node["entries"].is_array()) return false;
                for (const auto &entryNode : node["entries"]) {
                    if (!entryNode.is_object()) return false;
                    item.entries.push_back({entryNode.value("id", std::string{}), entryNode.value("date", std::string{}),
                                            entryNode.value("text", std::string{})});
                }
            }
            if (!ValidItem(item)) return false;
            out.items.push_back(std::move(item));
        }
        return true;
    } catch (...) {
        return false;
    }
}
} // namespace lume::core::progress
