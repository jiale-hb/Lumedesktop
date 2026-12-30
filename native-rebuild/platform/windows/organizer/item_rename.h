#pragma once
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace lume::platform::windows {
inline bool LnkPath(const std::filesystem::path& path) {
    return _wcsicmp(path.extension().c_str(), L".lnk") == 0;
}
inline bool ValidRenameLeaf(std::wstring_view name) {
    if (name.empty() || name.size() > 255 || name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"<>:\"/\\|?*") != name.npos) return false;
    for (auto ch : name) if (ch < 32) return false;
    auto stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.remove_suffix(1);
    const auto matches = [&](const wchar_t* reserved) {
        return CompareStringOrdinal(stem.data(), static_cast<int>(stem.size()), reserved, -1, TRUE) == CSTR_EQUAL;
    };
    if (matches(L"CON") || matches(L"PRN") || matches(L"AUX") || matches(L"NUL") ||
        matches(L"CONIN$") || matches(L"CONOUT$")) return false;
    if (stem.size() == 4 && std::wstring_view(L"123456789¹²³").find(stem.back()) != name.npos) {
        stem.remove_suffix(1);
        if (matches(L"COM") || matches(L"LPT")) return false;
    }
    return true;
}
inline std::optional<std::wstring> ItemRenameTarget(std::wstring_view original, std::wstring_view edited, bool lnk) {
    const std::filesystem::path source(original);
    if (!source.has_filename() || !source.has_parent_path() || !ValidRenameLeaf(edited)) return {};
    std::wstring leaf(edited);
    if (lnk && !LnkPath(leaf)) leaf += L".lnk";
    if (!ValidRenameLeaf(leaf)) return {};
    return (source.parent_path() / leaf).wstring();
}
inline bool RenameFileNoReplace(const std::wstring& source, const std::wstring& target) {
    // One same-directory move, including case-only edits. Never replace a
    // destination that appeared while the editor was open.
    return MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
}
}
