#include "platform/windows/notes/worklog_window.h"
#include <dwmapi.h>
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
