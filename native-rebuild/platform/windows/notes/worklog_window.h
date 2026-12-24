#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <string>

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
} // namespace lume::platform::windows
