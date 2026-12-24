#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lume::platform::windows {
// Standalone native editor for a dated work-log note. It draws a small dark
// window with standard EDIT controls, so Chinese IME input works without a
// WebView2 control and the manager page never has to pop up for a work log.
class WorkLogWindow final {
  public:
    using Save = std::function<bool(const std::string &title, const std::string &body)>;
    using Closed = std::function<void()>;
    WorkLogWindow();
    ~WorkLogWindow();
    WorkLogWindow(const WorkLogWindow &) = delete;
    WorkLogWindow &operator=(const WorkLogWindow &) = delete;
    // heading: window caption, also the fallback title when the title is cleared.
    bool Open(HINSTANCE instance, const std::wstring &heading, const std::wstring &title,
              const std::wstring &body, Save save, Closed closed = {});
    bool IsOpen() const noexcept;
    HWND Handle() const noexcept;
    void Close();
  private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

// Native editor for one work-progress item: title, today's progress entry and
// the dated timeline below it (newest first). Entries can be edited or removed.
// It reuses the same native window look as the work-log editor.
class ProgressWindow final {
  public:
    struct Entry {
        std::string id, date, text;
    };
    using Save = std::function<bool(const std::string &title, const std::vector<Entry> &entries)>;
    using Closed = std::function<void()>;
    ProgressWindow();
    ~ProgressWindow();
    ProgressWindow(const ProgressWindow &) = delete;
    ProgressWindow &operator=(const ProgressWindow &) = delete;
    // heading is the window caption; today ("YYYY-MM-DD") dates new entries.
    bool Open(HINSTANCE instance, const std::wstring &heading, const std::wstring &title,
              const std::vector<Entry> &entries, const std::string &today, Save save, Closed closed = {});
    bool IsOpen() const noexcept;
    HWND Handle() const noexcept;
    void Close();
  private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
} // namespace lume::platform::windows
