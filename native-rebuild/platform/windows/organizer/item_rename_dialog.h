#pragma once
#include "platform/windows/organizer/item_rename.h"
#include <algorithm>
#include <functional>
#include <utility>

namespace lume::platform::windows {
// Dock windows do not activate, so file names are edited in an owned dialog.
class ItemRenameDialog final {
public:
    static void Show(HWND owner, const std::wstring& path, bool english,
                     std::function<bool(const std::wstring&)> commit, bool traditional = false) {
        ItemRenameDialog dialog;
        dialog.commit = std::move(commit);
        dialog.english = english;
        dialog.traditional = traditional;
        const std::filesystem::path source(path);
        auto name = source.filename().wstring();
        const auto attributes = GetFileAttributesW(path.c_str());
        const bool shortcut = attributes != INVALID_FILE_ATTRIBUTES &&
            !(attributes & FILE_ATTRIBUTE_DIRECTORY) && LnkPath(source);
        if (shortcut) name = source.stem().wstring();
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.hInstance = instance;
        cls.lpfnWndProc = Procedure;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        cls.lpszClassName = L"LumeItemRenameDialog";
        if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        const auto dpi = IsWindow(owner) ? GetDpiForWindow(owner) : 96u;
        const auto px = [dpi](int value) { return MulDiv(value, dpi, 96); };
        RECT bounds{0, 0, px(410), px(150)};
        constexpr DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
        AdjustWindowRectExForDpi(&bounds, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
        RECT anchor{};
        GetWindowRect(owner, &anchor);
        const auto monitor = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(monitor, &info);
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const int x = std::clamp((anchor.left + anchor.right - width) / 2,
                                info.rcWork.left, std::max(info.rcWork.left, info.rcWork.right - width));
        const int y = std::clamp(anchor.top - height - px(12), info.rcWork.top,
                                std::max(info.rcWork.top, info.rcWork.bottom - height));
        const auto window = CreateWindowExW(WS_EX_DLGMODALFRAME, cls.lpszClassName,
            dialog.Text(L"重命名", L"重新命名", L"Rename"), style, x, y, width, height, owner, nullptr, instance, &dialog);
        if (!window) return;
        LOGFONTW font{};
        font.lfHeight = -px(14);
        wcscpy_s(font.lfFaceName, L"Segoe UI");
        const auto textFont = CreateFontIndirectW(&font);
        const auto control = [&](const wchar_t* kind, const wchar_t* text, DWORD flags,
                                 int id, int left, int top, int w, int h) {
            const auto child = CreateWindowExW(wcscmp(kind, L"EDIT") == 0 ? WS_EX_CLIENTEDGE : 0,
                kind, text, WS_CHILD | WS_VISIBLE | flags, px(left), px(top), px(w), px(h),
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(textFont), TRUE);
            return child;
        };
        control(L"STATIC", dialog.Text(L"名称", L"名稱", L"Name"), 0, 102, 16, 12, 370, 22);
        dialog.edit = control(L"EDIT", name.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, 100, 16, 36, 378, 28);
        SetPropW(dialog.edit, L"LumeRenameDialogState", &dialog);
        dialog.editProcedure = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(dialog.edit, GWLP_WNDPROC,
            reinterpret_cast<LONG_PTR>(EditProcedure)));
        SendMessageW(dialog.edit, EM_SETLIMITTEXT, 255, 0);
        dialog.status = control(L"STATIC", L"", 0, 101, 16, 68, 378, 30);
        control(L"BUTTON", dialog.Text(L"确定", L"確定", L"OK"), WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, 222, 108, 80, 28);
        control(L"BUTTON", dialog.Text(L"取消", L"取消", L"Cancel"), WS_TABSTOP, IDCANCEL, 314, 108, 80, 28);
        const bool disableOwner = IsWindowEnabled(owner) != FALSE;
        if (disableOwner) EnableWindow(owner, FALSE);
        ShowWindow(window, SW_SHOW);
        SetForegroundWindow(window);
        SetFocus(dialog.edit);
        const auto dot = name.find_last_of(L'.');
        SendMessageW(dialog.edit, EM_SETSEL, 0, !shortcut && !(attributes & FILE_ATTRIBUTE_DIRECTORY) &&
            dot != name.npos && dot > 0 ? dot : name.size());
        MSG message{};
        bool quit = false;
        while (IsWindow(window)) {
            const int received = GetMessageW(&message, nullptr, 0, 0);
            if (received <= 0) { quit = received == 0; break; }
            if (message.hwnd == dialog.edit && dialog.composing) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
                continue;
            }
            if ((message.hwnd == window || IsChild(window, message.hwnd)) && message.message == WM_KEYDOWN &&
                (message.wParam == VK_RETURN || message.wParam == VK_ESCAPE)) {
                const auto command = message.wParam == VK_ESCAPE || GetDlgCtrlID(GetFocus()) == IDCANCEL ? IDCANCEL : IDOK;
                SendMessageW(window, WM_COMMAND, command, 0);
            } else if (!IsDialogMessageW(window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (IsWindow(window)) DestroyWindow(window);
        if (disableOwner && IsWindow(owner)) EnableWindow(owner, TRUE);
        if (IsWindow(owner) && IsWindowVisible(owner)) SetForegroundWindow(owner);
        if (textFont) DeleteObject(textFont);
        if (quit) PostQuitMessage(static_cast<int>(message.wParam));
    }
    static void RefreshLanguage(bool english, bool traditional) {
        const bool values[]{english, traditional};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data)->BOOL {
            wchar_t name[64]{};
            if (!GetClassNameW(window, name, 64) || wcscmp(name, L"LumeItemRenameDialog")) return TRUE;
            auto* self = reinterpret_cast<ItemRenameDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            if (!self) return TRUE;
            const auto* values = reinterpret_cast<const bool*>(data);
            self->english = values[0]; self->traditional = values[1];
            SetWindowTextW(window, self->Text(L"重命名", L"重新命名", L"Rename"));
            SetWindowTextW(GetDlgItem(window, 102), self->Text(L"名称", L"名稱", L"Name"));
            SetWindowTextW(GetDlgItem(window, IDOK), self->Text(L"确定", L"確定", L"OK"));
            SetWindowTextW(GetDlgItem(window, IDCANCEL), self->Text(L"取消", L"取消", L"Cancel"));
            if (self->failed) self->ShowFailure();
            return TRUE;
        }, reinterpret_cast<LPARAM>(values));
    }
private:
    HWND edit = nullptr, status = nullptr;
    WNDPROC editProcedure = nullptr;
    bool english = false, traditional = false, submitting = false, composing = false, failed = false;
    std::function<bool(const std::wstring&)> commit;
    const wchar_t* Text(const wchar_t* simplified, const wchar_t* traditionalText, const wchar_t* englishText) const {
        return english ? englishText : traditional ? traditionalText : simplified;
    }
    void ShowFailure() {
        SetWindowTextW(status, Text(L"重命名失败，请检查名称、文件占用或同名文件后重试。",
            L"重新命名失敗，請檢查名稱、檔案是否使用中或有同名檔案後重試。",
            L"Could not rename. Check the name and try again."));
    }
    static LRESULT CALLBACK EditProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
        auto* self = static_cast<ItemRenameDialog*>(GetPropW(window, L"LumeRenameDialogState"));
        if (!self) return DefWindowProcW(window, message, w, l);
        if (message == WM_IME_STARTCOMPOSITION) self->composing = true;
        if (message == WM_IME_ENDCOMPOSITION) self->composing = false;
        const auto original = self->editProcedure;
        if (message == WM_NCDESTROY) RemovePropW(window, L"LumeRenameDialogState");
        return CallWindowProcW(original, window, message, w, l);
    }
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<ItemRenameDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<ItemRenameDialog*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self && message == WM_COMMAND && LOWORD(w) == IDOK && !self->submitting) {
            wchar_t text[256]{};
            GetWindowTextW(self->edit, text, _countof(text));
            self->submitting = true;
            const bool saved = self->commit && self->commit(text);
            self->submitting = false;
            if (saved) DestroyWindow(window);
            else {
                self->failed = true;
                self->ShowFailure();
                SetFocus(self->edit);
            }
            return 0;
        }
        if (self && ((message == WM_COMMAND && LOWORD(w) == IDCANCEL) || message == WM_CLOSE)) {
            DestroyWindow(window);
            return 0;
        }
        return DefWindowProcW(window, message, w, l);
    }
};
}
