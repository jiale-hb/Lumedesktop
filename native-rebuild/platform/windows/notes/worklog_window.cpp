#include "platform/windows/notes/worklog_window.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace lume::platform::windows {
namespace {
constexpr wchar_t kClass[] = L"LumeWorkLogEditor";
constexpr int kTitleLabel = 201, kTitleEdit = 202, kBodyLabel = 203, kBodyEdit = 204,
              kStatusText = 205, kSaveButton = 206, kCloseButton = 207;
constexpr COLORREF kBackground = RGB(24, 32, 46), kEditBackground = RGB(39, 50, 66),
                   kText = RGB(243, 246, 250), kDim = RGB(166, 177, 194),
                   kAccent = RGB(255, 209, 102), kAccentText = RGB(26, 34, 51),
                   kWarn = RGB(255, 180, 170);

std::wstring FromUtf8(const std::string &value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), text.data(), length);
    return text;
}
std::string ToUtf8(const std::wstring &value) {
    if (value.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string text(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), text.data(), length, nullptr, nullptr);
    return text;
}
// Multiline EDIT controls use CRLF; notes store LF.
std::wstring ForEdit(const std::wstring &value) {
    std::wstring out;
    out.reserve(value.size() + 16);
    for (const wchar_t c : value) {
        if (c == L'\r') continue;
        if (c == L'\n') out += L"\r\n";
        else out.push_back(c);
    }
    return out;
}
std::wstring FromEdit(const std::wstring &value) {
    std::wstring out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == L'\r' && i + 1 < value.size() && value[i + 1] == L'\n') continue;
        out.push_back(value[i]);
    }
    return out;
}
std::wstring TextOf(HWND control) {
    if (!control) return {};
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(control, text.data(), length + 1);
    text.resize(copied > 0 ? static_cast<std::size_t>(copied) : 0);
    return text;
}
std::wstring TrimTitle(std::wstring value) {
    std::wstring out;
    out.reserve(value.size());
    for (const wchar_t c : value)
        if (c != L'\r' && c != L'\n') out.push_back(c);
    const auto first = out.find_first_not_of(L" \t\u3000");
    if (first == std::wstring::npos) return {};
    const auto last = out.find_last_not_of(L" \t\u3000");
    return out.substr(first, last - first + 1);
}
} // namespace

struct WorkLogWindow::Impl : std::enable_shared_from_this<Impl> {
    HWND hwnd = nullptr, titleLabel = nullptr, titleEdit = nullptr, bodyLabel = nullptr,
         bodyEdit = nullptr, statusText = nullptr, saveButton = nullptr, closeButton = nullptr;
    HINSTANCE instance = nullptr;
    UINT dpi = 96;
    HFONT font = nullptr;
    HBRUSH backgroundBrush = nullptr, editBrush = nullptr;
    Save save;
    Closed closed;
    std::wstring heading, fallbackTitle, baseTitle, baseBody;
    COLORREF statusColor = kDim;
    bool dirty = false, saving = false, updating = false;
    ~Impl() {
        if (font) DeleteObject(font);
        if (backgroundBrush) DeleteObject(backgroundBrush);
        if (editBrush) DeleteObject(editBrush);
    }
    int S(int dip) const { return MulDiv(dip, static_cast<int>(dpi), 96); }
    HWND Get(int id) const { return GetDlgItem(hwnd, id); }

    void Layout() {
        if (!hwnd) return;
        RECT client{};
        GetClientRect(hwnd, &client);
        const int width = client.right - client.left, height = client.bottom - client.top;
        const int margin = S(22), inner = std::max(0, width - 2 * margin);
        const int labelH = S(18), editH = S(34), gap = S(6), buttonH = S(36), buttonW = S(92);
        int y = margin - S(4);
        MoveWindow(titleLabel, margin, y, inner, labelH, TRUE);
        y += labelH + gap;
        MoveWindow(titleEdit, margin, y, inner, editH, TRUE);
        y += editH + S(14);
        MoveWindow(bodyLabel, margin, y, inner, labelH, TRUE);
        y += labelH + gap;
        const int footer = S(52);
        const int bodyH = std::max(S(120), height - y - footer);
        MoveWindow(bodyEdit, margin, y, inner, bodyH, TRUE);
        const int buttonY = height - S(18) - buttonH;
        const int statusW = std::max(0, inner - 2 * buttonW - S(24));
        MoveWindow(statusText, margin, buttonY + S(6), statusW, S(24), TRUE);
        MoveWindow(saveButton, width - margin - buttonW, buttonY, buttonW, buttonH, TRUE);
        MoveWindow(closeButton, width - margin - 2 * buttonW - S(10), buttonY, buttonW, buttonH, TRUE);
    }
    void SetStatus(const std::wstring &text, COLORREF color = kDim) {
        statusColor = color;
        if (statusText) SetWindowTextW(statusText, text.c_str());
        if (statusText) InvalidateRect(statusText, nullptr, TRUE);
    }
    void UpdateDirty() {
        if (updating) return;
        const bool next = TextOf(titleEdit) != baseTitle || FromEdit(TextOf(bodyEdit)) != baseBody;
        if (next == dirty) return;
        dirty = next;
        SetStatus(dirty ? L"有未保存的修改" : L"", kDim);
        if (saveButton) InvalidateRect(saveButton, nullptr, TRUE);
    }
    void DoSave() {
        if (saving || !hwnd) return;
        std::wstring title = TrimTitle(TextOf(titleEdit));
        if (title.empty()) title = fallbackTitle;
        const std::wstring rawBody = FromEdit(TextOf(bodyEdit));
        const std::string titleUtf8 = ToUtf8(title), bodyUtf8 = ToUtf8(rawBody);
        if (titleUtf8.size() > 600 || bodyUtf8.size() > 1000000) {
            SetStatus(L"内容过长，无法保存（正文上限约 1 MB）", kWarn);
            return;
        }
        saving = true;
        SetStatus(L"正在保存…", kDim);
        const bool ok = save && save(titleUtf8, bodyUtf8);
        saving = false;
        if (!ok) {
            SetStatus(L"保存失败，请重试", kWarn);
            return;
        }
        baseTitle = title;
        baseBody = rawBody;
        dirty = false;
        if (hwnd) DestroyWindow(hwnd);
    }
    void DrawButton(const DRAWITEMSTRUCT &item) const {
        if (item.CtlID != kSaveButton && item.CtlID != kCloseButton) return;
        const bool primary = item.CtlID == kSaveButton;
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const COLORREF fill = primary ? (pressed ? RGB(238, 192, 86) : kAccent)
                                      : (pressed ? RGB(52, 66, 88) : kEditBackground);
        const COLORREF border = primary ? RGB(255, 220, 130) : RGB(74, 90, 114);
        const COLORREF text = primary ? kAccentText : kText;
        HDC dc = item.hDC;
        // RoundRect leaves the corners untouched; fill them with the window colour first.
        FillRect(dc, &item.rcItem, backgroundBrush);
        HPEN pen = CreatePen(PS_SOLID, 1, border);
        HBRUSH brush = CreateSolidBrush(fill);
        const auto oldPen = static_cast<HPEN>(SelectObject(dc, pen));
        const auto oldBrush = static_cast<HBRUSH>(SelectObject(dc, brush));
        RoundRect(dc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom, S(18), S(18));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);
        wchar_t label[64]{};
        GetWindowTextW(item.hwndItem, label, 64);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, text);
        const auto oldFont = static_cast<HFONT>(SelectObject(dc, font));
        RECT rect = item.rcItem;
        DrawTextW(dc, label, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, oldFont);
    }

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            auto *created = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
            created->hwnd = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
            return DefWindowProcW(window, message, wparam, lparam);
        }
        if (!self) return DefWindowProcW(window, message, wparam, lparam);
        switch (message) {
        case WM_CREATE: {
            self->dpi = GetDpiForWindow(window);
            if (!self->dpi) self->dpi = 96;
            self->font = CreateFontW(-MulDiv(11, static_cast<int>(self->dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                     DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            self->backgroundBrush = CreateSolidBrush(kBackground);
            self->editBrush = CreateSolidBrush(kEditBackground);
            const auto child = [&](const wchar_t *kind, const std::wstring &text, DWORD style, DWORD exStyle, int id) {
                return CreateWindowExW(exStyle, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                                       window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), self->instance, nullptr);
            };
            self->titleLabel = child(L"STATIC", L"标题", SS_LEFT | SS_NOPREFIX, 0, kTitleLabel);
            self->titleEdit = child(L"EDIT", self->heading, WS_TABSTOP | ES_LEFT | ES_AUTOHSCROLL, 0, kTitleEdit);
            self->bodyLabel = child(L"STATIC", L"今天做了什么", SS_LEFT | SS_NOPREFIX, 0, kBodyLabel);
            self->bodyEdit = child(L"EDIT", L"", WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, kBodyEdit);
            self->statusText = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, kStatusText);
            self->saveButton = child(L"BUTTON", L"保存", WS_TABSTOP | BS_OWNERDRAW, 0, kSaveButton);
            self->closeButton = child(L"BUTTON", L"关闭", WS_TABSTOP | BS_OWNERDRAW, 0, kCloseButton);
            if (!self->titleEdit || !self->bodyEdit || !self->saveButton || !self->closeButton) return -1;
            for (const HWND control : {self->titleLabel, self->titleEdit, self->bodyLabel, self->bodyEdit,
                                       self->statusText, self->saveButton, self->closeButton})
                SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(self->font), TRUE);
            SendMessageW(self->titleEdit, EM_SETLIMITTEXT, 1024, 0);
            SendMessageW(self->bodyEdit, EM_SETLIMITTEXT, 1000000, 0);
            // Dark scrollbars to match the window; an older system without the
            // theme just keeps its default scrollbar.
            if (const auto uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
                using SetWindowThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
                auto address = GetProcAddress(uxtheme, "SetWindowTheme");
                SetWindowThemeFn setTheme = nullptr;
                static_assert(sizeof(setTheme) == sizeof(address));
                std::memcpy(&setTheme, &address, sizeof(setTheme));
                if (setTheme) {
                    setTheme(self->bodyEdit, L"DarkMode_Explorer", nullptr);
                    setTheme(self->titleEdit, L"DarkMode_Explorer", nullptr);
                }
                FreeLibrary(uxtheme);
            }
            SendMessageW(self->bodyEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(self->S(8), self->S(8)));
            SendMessageW(self->titleEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(self->S(8), self->S(8)));
            self->Layout();
            self->SetFocusToBody();
            return 0;
        }
        case WM_SIZE:
            self->Layout();
            return 0;
        case WM_GETMINMAXINFO: {
            auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
            info->ptMinTrackSize = {self->S(470), self->S(380)};
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wparam), &client, self->backgroundBrush);
            return 1;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, kText);
            SetBkColor(dc, kEditBackground);
            return reinterpret_cast<LRESULT>(self->editBrush);
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            const HWND control = reinterpret_cast<HWND>(lparam);
            const bool status = control == self->statusText;
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, kBackground);
            SetTextColor(dc, status ? self->statusColor : kDim);
            return reinterpret_cast<LRESULT>(self->backgroundBrush);
        }
        case WM_DRAWITEM:
            self->DrawButton(*reinterpret_cast<const DRAWITEMSTRUCT *>(lparam));
            return TRUE;
        case WM_COMMAND: {
            const int id = LOWORD(wparam), code = HIWORD(wparam);
            if ((id == kTitleEdit || id == kBodyEdit) && code == EN_CHANGE) {
                self->UpdateDirty();
                return 0;
            }
            if (id == kSaveButton && code == BN_CLICKED) {
                self->DoSave();
                return 0;
            }
            if (id == kCloseButton && code == BN_CLICKED) {
                DestroyWindow(window);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY: {
            self->hwnd = nullptr;
            auto closed = std::move(self->closed);
            if (closed) closed();
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            self->hwnd = nullptr;
            break;
        default:
            break;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    void SetFocusToBody() const {
        if (!bodyEdit) return;
        SetFocus(bodyEdit);
        const int length = GetWindowTextLengthW(bodyEdit);
        SendMessageW(bodyEdit, EM_SETSEL, static_cast<WPARAM>(length), static_cast<LPARAM>(length));
    }
};

WorkLogWindow::WorkLogWindow() = default;
WorkLogWindow::~WorkLogWindow() { Close(); }

bool WorkLogWindow::Open(HINSTANCE instance, const std::wstring &heading, const std::wstring &title,
                         const std::wstring &body, Save save, Closed closed) {
    if (impl_ && impl_->hwnd) {
        ShowWindow(impl_->hwnd, IsIconic(impl_->hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(impl_->hwnd);
        impl_->SetFocusToBody();
        return true;
    }
    if (impl_) {
        auto previous = std::move(impl_);
        previous->closed = {};
    }
    auto state = std::make_shared<Impl>();
    state->instance = instance;
    state->heading = heading;
    state->fallbackTitle = heading;
    state->baseTitle = title;
    state->baseBody = body;
    state->save = std::move(save);
    state->closed = std::move(closed);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = Impl::Proc;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    POINT cursor{};
    GetCursorPos(&cursor);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor);
    UINT dpiX = 96, dpiY = 96;
    using MonitorDpi = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
    if (const auto shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        auto address = GetProcAddress(shcore, "GetDpiForMonitor");
        MonitorDpi query = nullptr;
        static_assert(sizeof(query) == sizeof(address));
        std::memcpy(&query, &address, sizeof(query));
        if (query) query(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), 0, &dpiX, &dpiY);
        FreeLibrary(shcore);
    }
    if (!dpiX) dpiX = 96;
    const int width = MulDiv(620, static_cast<int>(dpiX), 96), height = MulDiv(470, static_cast<int>(dpiX), 96);
    const int workLeft = monitor.rcWork.left, workTop = monitor.rcWork.top;
    const int workWidth = monitor.rcWork.right - monitor.rcWork.left;
    const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top;
    const int x = workLeft + std::max(0, (workWidth - width) / 2);
    const int y = workTop + std::max(0, (workHeight - height) / 2);
    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, heading.c_str(),
                                        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                                        x, y, width, height, nullptr, nullptr, instance, state.get());
    if (!window) return false;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    const DWORD corners = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(window, 33, &corners, sizeof(corners));
    impl_ = state;
    if (state->titleEdit) SetWindowTextW(state->titleEdit, ForEdit(title).c_str());
    if (state->bodyEdit) {
        state->updating = true;
        SetWindowTextW(state->bodyEdit, ForEdit(body).c_str());
        state->updating = false;
    }
    state->updating = false;
    state->dirty = false;
    state->SetStatus(L"", kDim);
    state->Layout();
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetForegroundWindow(window);
    state->SetFocusToBody();
    return true;
}
bool WorkLogWindow::IsOpen() const noexcept { return impl_ && impl_->hwnd; }
HWND WorkLogWindow::Handle() const noexcept { return impl_ ? impl_->hwnd : nullptr; }
void WorkLogWindow::Close() {
    if (!impl_) return;
    auto state = std::move(impl_);
    state->closed = {};
    if (state->hwnd) DestroyWindow(state->hwnd);
    state->hwnd = nullptr;
}
} // namespace lume::platform::windows

namespace lume::platform::windows {
namespace {
constexpr wchar_t kProgressClass[] = L"LumeProgressEditor";
constexpr int kPTitleLabel = 301, kPTitleEdit = 302, kPTodayLabel = 303, kPTodayEdit = 304,
              kPTimelineLabel = 305, kPTimeline = 306, kPStatus = 307, kPSave = 308, kPClose = 309;
struct TimelineRow {
    bool header = false;
    std::string date, id;
    std::wstring text;
};
struct TimelineHit {
    int row = -1;
    int part = 0; // 0 text, 1 delete button
};
std::wstring ShortDay(const std::string &day) {
    if (day.size() >= 10) return std::wstring(day.begin() + 5, day.begin() + 10);
    return std::wstring(day.begin(), day.end());
}
} // namespace

struct ProgressWindow::Impl : std::enable_shared_from_this<Impl> {
    HWND hwnd = nullptr, titleLabel = nullptr, titleEdit = nullptr, todayLabel = nullptr, todayEdit = nullptr,
         timelineLabel = nullptr, timeline = nullptr, status = nullptr, saveButton = nullptr, closeButton = nullptr;
    HINSTANCE instance = nullptr;
    UINT dpi = 96;
    HFONT font = nullptr, boldFont = nullptr, smallFont = nullptr;
    HBRUSH backgroundBrush = nullptr, editBrush = nullptr;
    Save save;
    Closed closed;
    std::string today;
    std::wstring baseTitle, statusMessage;
    COLORREF statusColor = kDim;
    bool dirty = false, saving = false, updating = false;
    std::vector<Entry> entries;      // edited working copy, newest first
    std::vector<TimelineRow> rows;
    RECT timelineClient{};
    int scroll = 0, contentH = 0;
    int S(int dip) const { return MulDiv(dip, static_cast<int>(dpi), 96); }
    std::wstring titlePlaceholder = L"要跟进的事（例如：新产线 GMP 符合性整改）";
    std::wstring todayPlaceholder = L"今天做到哪一步了？直接写一句话…";
    ~Impl() {
        if (font) DeleteObject(font);
        if (boldFont) DeleteObject(boldFont);
        if (smallFont) DeleteObject(smallFont);
        if (backgroundBrush) DeleteObject(backgroundBrush);
        if (editBrush) DeleteObject(editBrush);
    }
    std::string Today() const { return today.empty() ? std::string("2000-01-01") : today; }

    void BuildRows() {
        rows.clear();
        // Group entries by day, newest day first, preserving their order within a day.
        std::vector<std::string> days;
        for (const auto &entry : entries)
            if (std::find(days.begin(), days.end(), entry.date) == days.end()) days.push_back(entry.date);
        std::sort(days.begin(), days.end(), [](const std::string &a, const std::string &b) { return a > b; });
        for (const auto &day : days) {
            TimelineRow header;
            header.header = true;
            header.date = day;
            rows.push_back(std::move(header));
            for (const auto &entry : entries) {
                if (entry.date != day) continue;
                TimelineRow row;
                row.id = entry.id;
                row.date = entry.date;
                row.text = FromUtf8(entry.text);
                rows.push_back(std::move(row));
            }
        }
        contentH = 0;
        for (const auto &row : rows) contentH += row.header ? S(26) : RowHeight(row.text);
        contentH += S(12);
        const int viewH = std::max(S(120), static_cast<int>(timelineClient.bottom) - static_cast<int>(timelineClient.top));
        scroll = std::clamp(scroll, 0, contentH > viewH ? contentH - viewH : 0);
    }
    int RowHeight(const std::wstring &text) const {
        if (text.empty()) return S(30);
        const int width = std::max(S(80), static_cast<int>(timelineClient.right) - S(66));
        const int lines = std::max(1, std::min(4, static_cast<int>((text.size() * S(14)) / std::max(1, width)) + 1));
        return S(8) + lines * S(19) + S(8);
    }
    int HitTimeline(POINT p) const {
        int y = -scroll;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto &row = rows[i];
            const int height = row.header ? S(26) : RowHeight(row.text);
            if (p.y >= y && p.y < y + height) {
                if (row.header) return -1;
                const RECT del{timelineClient.right - S(52), y + S(6), timelineClient.right - S(10), y + height - S(6)};
                return static_cast<int>(i) | (PtInRect(&del, p) ? 0x10000 : 0);
            }
            y += height;
        }
        return -1;
    }
    void SetStatus(const std::wstring &text, COLORREF color = kDim) {
        statusColor = color;
        statusMessage = text;
        if (status) InvalidateRect(status, nullptr, TRUE);
    }
    void UpdateDirty() {
        if (updating) return;
        BuildRows();
        // New, unsaved entries or edits count as dirty; a fresh item can still be saved with its title.
        const bool changed = TrimTitle(TextOf(titleEdit)) != baseTitle || HasEdits();
        if (changed == dirty) return;
        dirty = changed;
        if (dirty) SetStatus(L"有未保存的修改"); else SetStatus(L"");
    }
    bool HasEdits() const {
        // The working copy differs from what was loaded: compare against the saved snapshot.
        return entries.size() != savedEntries.size();
    }
    std::vector<Entry> savedEntries;
    void MeasureTimeline() {
        if (!timeline) return;
        GetClientRect(timeline, &timelineClient);
        const int viewH = std::max(S(120), static_cast<int>(timelineClient.bottom) - static_cast<int>(timelineClient.top));
        const int next = std::clamp(scroll, 0, std::max(0, contentH - viewH));
        if (next != scroll) scroll = next;
        InvalidateRect(timeline, nullptr, FALSE);
    }
    void Layout() {
        if (!hwnd) return;
        RECT client{};
        GetClientRect(hwnd, &client);
        const int width = client.right - client.left, height = client.bottom - client.top;
        const int margin = S(22), inner = std::max(0, width - 2 * margin);
        const int labelH = S(18), editH = S(34), gap = S(6), buttonH = S(36), buttonW = S(92);
        int y = margin - S(4);
        MoveWindow(titleLabel, margin, y, inner, labelH, TRUE);
        y += labelH + gap;
        MoveWindow(titleEdit, margin, y, inner, editH, TRUE);
        y += editH + S(12);
        MoveWindow(todayLabel, margin, y, inner, labelH, TRUE);
        y += labelH + gap;
        MoveWindow(todayEdit, margin, y, inner, editH, TRUE);
        y += editH + S(12);
        MoveWindow(timelineLabel, margin, y, inner, labelH, TRUE);
        y += labelH + gap;
        const int footer = S(52);
        const int listH = std::max(S(110), height - y - footer);
        MoveWindow(timeline, margin, y, inner, listH, TRUE);
        const int buttonY = height - S(18) - buttonH;
        const int statusW = std::max(0, inner - 2 * buttonW - S(24));
        MoveWindow(status, margin, buttonY + S(6), statusW, S(24), TRUE);
        MoveWindow(saveButton, width - margin - buttonW, buttonY, buttonW, buttonH, TRUE);
        MoveWindow(closeButton, width - margin - 2 * buttonW - S(10), buttonY, buttonW, buttonH, TRUE);
        MeasureTimeline();
    }
    void DoSave() {
        if (saving || !hwnd) return;
        const std::wstring title = TrimTitle(TextOf(titleEdit));
        if (title.empty()) {
            SetStatus(L"请先填写要跟进的事", kWarn);
            return;
        }
        std::vector<Entry> next;
        // Apply the text typed in today's box as the newest entry for today.
        const std::wstring pending = FromEdit(TextOf(todayEdit));
        if (!pending.empty()) {
            const std::string utf8 = ToUtf8(pending);
            if (utf8.size() > 4000) { SetStatus(L"进度内容过长（上限 4000 字节）", kWarn); return; }
            const std::string id = "e-" + std::to_string(entries.size() + 1) + "-" + today;
            next.push_back({id, Today(), utf8});
        }
        for (const auto &entry : entries) next.push_back(entry);
        if (next.size() > 200) { SetStatus(L"进度条目已达上限（200 条）", kWarn); return; }
        const std::string titleUtf8 = ToUtf8(title);
        if (titleUtf8.size() > 600) { SetStatus(L"标题过长（上限 600 字节）", kWarn); return; }
        saving = true;
        SetStatus(L"正在保存…");
        const bool ok = save && save(titleUtf8, next);
        saving = false;
        if (!ok) { SetStatus(L"保存失败，请重试", kWarn); return; }
        if (hwnd) DestroyWindow(hwnd);
    }
    void DrawTimeline(HDC dc) const {
        RECT client = timelineClient;
        FillRect(dc, &client, editBrush);
        // Rounded panel border, drawn inside the content area.
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(66, 82, 108));
        HBRUSH hollow = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
        const auto oldPen = static_cast<HPEN>(SelectObject(dc, pen));
        const auto oldBrush = static_cast<HBRUSH>(SelectObject(dc, hollow));
        RoundRect(dc, 0, 0, client.right, client.bottom, S(14), S(14));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        SetBkMode(dc, TRANSPARENT);
        const int saved = SaveDC(dc);
        IntersectClipRect(dc, 1, 1, client.right - 1, client.bottom - 1);
        if (rows.empty()) {
            const auto old = static_cast<HFONT>(SelectObject(dc, smallFont));
            SetTextColor(dc, kDim);
            RECT r{S(14), S(14), client.right - S(14), S(42)};
            DrawTextW(dc, L"还没有进度记录。在上面写一句今天做到哪了，保存后这里会按日期排成时间线。", -1, &r, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(dc, old);
        }
        int y = -scroll;
        for (const auto &row : rows) {
            if (row.header) {
                const int h = S(26);
                if (y + h > 0 && y < client.bottom) {
                    const auto old = static_cast<HFONT>(SelectObject(dc, smallFont));
                    SetTextColor(dc, kAccent);
                    RECT r{S(14), y + S(6), client.right - S(56), y + h};
                    const std::wstring label = ShortDay(row.date);
                    DrawTextW(dc, label.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
                    const int tw = static_cast<int>(label.size() * S(8)) + S(8);
                    HPEN line = CreatePen(PS_SOLID, 1, RGB(60, 74, 98));
                    const auto oldPenLine = static_cast<HPEN>(SelectObject(dc, line));
                    MoveToEx(dc, S(14) + tw + S(6), y + S(14), nullptr);
                    LineTo(dc, client.right - S(14), y + S(14));
                    SelectObject(dc, oldPenLine);
                    DeleteObject(line);
                    SelectObject(dc, old);
                }
                y += h;
                continue;
            }
            const int h = RowHeight(row.text);
            if (y + h > 0 && y < client.bottom) {
                const RECT bg{S(8), y + S(3), client.right - S(8), y + h - S(3)};
                HBRUSH card = CreateSolidBrush(RGB(46, 59, 79));
                const auto oldBrushCard = static_cast<HBRUSH>(SelectObject(dc, card));
                RoundRect(dc, bg.left, bg.top, bg.right, bg.bottom, S(10), S(10));
                SelectObject(dc, oldBrushCard);
                DeleteObject(card);
                const RECT textRect{S(16), y + S(8), client.right - S(58), y + h - S(4)};
                const auto old = static_cast<HFONT>(SelectObject(dc, font));
                SetTextColor(dc, kText);
                DrawTextW(dc, row.text.c_str(), -1, const_cast<RECT *>(&textRect), DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                SelectObject(dc, old);
                // Delete button: an x in the row's top-right corner.
                const RECT del{client.right - S(48), y + S(8), client.right - S(14), y + S(40)};
                const auto oldSmall = static_cast<HFONT>(SelectObject(dc, smallFont));
                SetTextColor(dc, kDim);
                DrawTextW(dc, L"删除", -1, const_cast<RECT *>(&del), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(dc, oldSmall);
            }
            y += h;
        }
        RestoreDC(dc, saved);
        // Scroll indicator when the timeline is longer than the box.
        const int viewHeight = static_cast<int>(client.bottom);
        if (contentH > viewHeight) {
            const int track = viewHeight - 8;
            const int thumb = std::max(24, track * viewHeight / std::max(1, contentH));
            const int maxScroll = std::max(1, contentH - viewHeight);
            const int top = 4 + (track - thumb) * scroll / maxScroll;
            HBRUSH brush = CreateSolidBrush(RGB(96, 112, 138));
            RECT bar{client.right - 6, top, client.right - 3, top + thumb};
            FillRect(dc, &bar, brush);
            DeleteObject(brush);
        }
    }
    void DrawButton(const DRAWITEMSTRUCT &item) const {
        if (item.CtlID != kPSave && item.CtlID != kPClose) return;
        const bool primary = item.CtlID == kPSave;
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const COLORREF fill = primary ? (pressed ? RGB(238, 192, 86) : kAccent)
                                      : (pressed ? RGB(52, 66, 88) : kEditBackground);
        const COLORREF border = primary ? RGB(255, 220, 130) : RGB(74, 90, 114);
        const COLORREF textColor = primary ? kAccentText : kText;
        HDC dc = item.hDC;
        FillRect(dc, &item.rcItem, backgroundBrush);
        HPEN pen = CreatePen(PS_SOLID, 1, border);
        HBRUSH brush = CreateSolidBrush(fill);
        const auto oldPen = static_cast<HPEN>(SelectObject(dc, pen));
        const auto oldBrush = static_cast<HBRUSH>(SelectObject(dc, brush));
        RoundRect(dc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom, S(18), S(18));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);
        wchar_t label[64]{};
        GetWindowTextW(item.hwndItem, label, 64);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, textColor);
        const auto oldFont = static_cast<HFONT>(SelectObject(dc, font));
        RECT rect = item.rcItem;
        DrawTextW(dc, label, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, oldFont);
    }
    static LRESULT CALLBACK TimelineProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto **slot = reinterpret_cast<Impl **>(GetWindowLongPtrW(window, GWLP_USERDATA));
        auto *self = slot ? *slot : nullptr;
        if (message == WM_NCCREATE) {
            auto *payload = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&payload->timelineSlot));
            payload->timelineSlot = payload;
            self = payload;
        }
        if (!self) return DefWindowProcW(window, message, wparam, lparam);
        switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window, &ps);
            self->DrawTimeline(dc);
            EndPaint(window, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            self->MeasureTimeline();
            return 0;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA;
            self->scroll = std::clamp(self->scroll - delta * self->S(40), 0, std::max(0, self->contentH - std::max(self->S(120), static_cast<int>(self->timelineClient.bottom))));
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            const int hit = self->HitTimeline(p);
            if (hit >= 0) {
                if ((hit & 0x10000) && (hit & 0xFFFF) < static_cast<int>(self->rows.size())) {
                    const auto &row = self->rows[static_cast<std::size_t>(hit & 0xFFFF)];
                    auto &entries = self->entries;
                    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const Entry &entry) { return entry.id == row.id; }), entries.end());
                    self->BuildRows();
                    self->UpdateDirty();
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetFocus(window);
            return 0;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        default:
            break;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    Impl *timelineSlot = nullptr;
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            auto *created = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
            created->hwnd = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
            return DefWindowProcW(window, message, wparam, lparam);
        }
        if (!self) return DefWindowProcW(window, message, wparam, lparam);
        switch (message) {
        case WM_CREATE: {
            self->dpi = GetDpiForWindow(window);
            if (!self->dpi) self->dpi = 96;
            self->font = CreateFontW(-MulDiv(11, static_cast<int>(self->dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                     DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            self->boldFont = CreateFontW(-MulDiv(11, static_cast<int>(self->dpi), 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                         DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            self->smallFont = CreateFontW(-MulDiv(10, static_cast<int>(self->dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                          DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
            self->backgroundBrush = CreateSolidBrush(kBackground);
            self->editBrush = CreateSolidBrush(kEditBackground);
            const auto child = [&](const wchar_t *kind, const std::wstring &text, DWORD style, DWORD exStyle, int id) {
                return CreateWindowExW(exStyle, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                                       window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), self->instance, nullptr);
            };
            self->titleLabel = child(L"STATIC", L"进度表", SS_LEFT | SS_NOPREFIX, 0, kPTitleLabel);
            self->titleEdit = child(L"EDIT", L"", WS_TABSTOP | ES_LEFT | ES_AUTOHSCROLL, 0, kPTitleEdit);
            self->todayLabel = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, kPTodayLabel);
            self->todayEdit = child(L"EDIT", L"", WS_TABSTOP | ES_LEFT | ES_AUTOHSCROLL, 0, kPTodayEdit);
            self->timelineLabel = child(L"STATIC", L"历史进度（按日期，最新在上）", SS_LEFT | SS_NOPREFIX, 0, kPTimelineLabel);
            WNDCLASSEXW timelineClass{};
            timelineClass.cbSize = sizeof(timelineClass);
            timelineClass.hInstance = self->instance;
            timelineClass.lpfnWndProc = TimelineProc;
            timelineClass.lpszClassName = L"LumeProgressTimeline";
            timelineClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            RegisterClassExW(&timelineClass);
            // Own-drawn child: no standard control font or focus rectangle so
            // rows are not stretched by the 9pt control font.
            self->timeline = CreateWindowExW(0, L"LumeProgressTimeline", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                             window, nullptr, self->instance, self);
            self->status = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, kPStatus);
            self->saveButton = child(L"BUTTON", L"保存", WS_TABSTOP | BS_OWNERDRAW, 0, kPSave);
            self->closeButton = child(L"BUTTON", L"关闭", WS_TABSTOP | BS_OWNERDRAW, 0, kPClose);
            if (!self->titleEdit || !self->todayEdit || !self->timeline || !self->saveButton || !self->closeButton) return -1;
            for (const HWND control : {self->titleLabel, self->titleEdit, self->todayLabel, self->todayEdit,
                                       self->timelineLabel, self->status, self->saveButton, self->closeButton})
                SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(self->font), TRUE);
            SendMessageW(self->titleEdit, EM_SETLIMITTEXT, 1024, 0);
            SendMessageW(self->todayEdit, EM_SETLIMITTEXT, 4000, 0);
            SendMessageW(self->titleEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(self->S(8), self->S(8)));
            SendMessageW(self->todayEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(self->S(8), self->S(8)));
            SendMessageW(self->titleEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(self->titlePlaceholder.c_str()));
            SendMessageW(self->todayEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(self->todayPlaceholder.c_str()));
            self->Layout();
            return 0;
        }
        case WM_SIZE:
            self->Layout();
            return 0;
        case WM_PRINTCLIENT:
            return 0;
        case WM_GETMINMAXINFO: {
            auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
            info->ptMinTrackSize = {self->S(470), self->S(430)};
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wparam), &client, self->backgroundBrush);
            return 1;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, kText);
            SetBkColor(dc, kEditBackground);
            return reinterpret_cast<LRESULT>(self->editBrush);
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            const HWND control = reinterpret_cast<HWND>(lparam);
            const bool statusCtl = control == self->status;
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, kBackground);
            SetTextColor(dc, statusCtl ? self->statusColor : kDim);
            return reinterpret_cast<LRESULT>(self->backgroundBrush);
        }
        case WM_DRAWITEM:
            self->DrawButton(*reinterpret_cast<const DRAWITEMSTRUCT *>(lparam));
            return TRUE;
        case WM_COMMAND: {
            const int id = LOWORD(wparam), code = HIWORD(wparam);
            if ((id == kPTitleEdit || id == kPTodayEdit) && code == EN_CHANGE) {
                self->UpdateDirty();
                return 0;
            }
            if (id == kPSave && code == BN_CLICKED) {
                self->DoSave();
                return 0;
            }
            if (id == kPClose && code == BN_CLICKED) {
                DestroyWindow(window);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY: {
            self->hwnd = nullptr;
            auto closed = std::move(self->closed);
            if (closed) closed();
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            self->hwnd = nullptr;
            break;
        default:
            break;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
};

ProgressWindow::ProgressWindow() = default;
ProgressWindow::~ProgressWindow() { Close(); }

bool ProgressWindow::Open(HINSTANCE instance, const std::wstring &heading, const std::wstring &title,
                          const std::vector<Entry> &entries, const std::string &today, Save save, Closed closed) {
    if (impl_ && impl_->hwnd) {
        ShowWindow(impl_->hwnd, IsIconic(impl_->hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(impl_->hwnd);
        return true;
    }
    if (impl_) {
        auto previous = std::move(impl_);
        previous->closed = {};
    }
    auto state = std::make_shared<Impl>();
    state->instance = instance;
    state->today = today;
    state->save = std::move(save);
    state->closed = std::move(closed);
    state->entries = entries;
    state->savedEntries = entries;
    state->baseTitle = title;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = Impl::Proc;
    wc.lpszClassName = kProgressClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    POINT cursor{};
    GetCursorPos(&cursor);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor);
    UINT dpiX = 96, dpiY = 96;
    using MonitorDpi = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
    if (const auto shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        auto address = GetProcAddress(shcore, "GetDpiForMonitor");
        MonitorDpi query = nullptr;
        static_assert(sizeof(query) == sizeof(address));
        std::memcpy(&query, &address, sizeof(query));
        if (query) query(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), 0, &dpiX, &dpiY);
        FreeLibrary(shcore);
    }
    if (!dpiX) dpiX = 96;
    const int width = MulDiv(620, static_cast<int>(dpiX), 96), height = MulDiv(560, static_cast<int>(dpiX), 96);
    const int workLeft = monitor.rcWork.left, workTop = monitor.rcWork.top;
    const int workWidth = monitor.rcWork.right - monitor.rcWork.left;
    const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top;
    const int x = workLeft + std::max(0, (workWidth - width) / 2);
    const int y = workTop + std::max(0, (workHeight - height) / 2);
    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, kProgressClass, heading.c_str(),
                                        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
                                        x, y, width, height, nullptr, nullptr, instance, state.get());
    if (!window) return false;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    const DWORD corners = 2;
    DwmSetWindowAttribute(window, 33, &corners, sizeof(corners));
    const COLORREF captionColor = RGB(24, 32, 46);
    const COLORREF captionText = RGB(240, 244, 250);
    DwmSetWindowAttribute(window, 35, &captionColor, sizeof(captionColor));
    DwmSetWindowAttribute(window, 36, &captionText, sizeof(captionText));
    impl_ = state;
    state->updating = true;
    SetWindowTextW(state->titleEdit, title.c_str());
    {
        const std::wstring todayLabel = L"今天（" + FromUtf8(today) + L"）— 新增今日进度";
        SetWindowTextW(state->todayLabel, todayLabel.c_str());
    }
    SetWindowTextW(state->todayEdit, L"");
    state->updating = false;
    state->BuildRows();
    state->Layout();
    state->MeasureTimeline();
    state->SetStatus(L"");
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetForegroundWindow(window);
    // An existing item with no timeline yet starts on the title, so it can be renamed.
    if (title.empty() || entries.empty()) SetFocus(state->titleEdit);
    else SetFocus(state->todayEdit);
    return true;
}
bool ProgressWindow::IsOpen() const noexcept { return impl_ && impl_->hwnd; }
HWND ProgressWindow::Handle() const noexcept { return impl_ ? impl_->hwnd : nullptr; }
void ProgressWindow::Close() {
    if (!impl_) return;
    auto state = std::move(impl_);
    state->closed = {};
    if (state->hwnd) DestroyWindow(state->hwnd);
    state->hwnd = nullptr;
}
} // namespace lume::platform::windows
