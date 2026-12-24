#pragma once
#include "core/notes/notes_store.h"
#include "core/progress/progress_store.h"
#include "core/settings/file_store.h"
#include "apps/shell/native_material_request.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lume::shell {
struct NotesSessionOptions {
    // Explicit UTF-8 filenames: the notes document and the desktop widget preferences.
    std::string notesPath, widgetPath;
    // Never shows the desktop widget, even for saved enabled preferences.
    bool verification = false;
    settings::IFileStore *files = nullptr;
    // UI-thread state changes from the widget itself (close, bounds, material).
    std::function<void(const std::wstring &)> notify = {};
    std::function<notes::Millis()> now = {};
    // Preview tools only: a separate WebView2 profile for the notes window.
    std::wstring webviewProfile;
};
// Owns the local notes document, the standalone notes window and the small
// desktop note. Pages edit notes only through scope "notes" messages.
class NotesSession final {
  public:
    NotesSession(HINSTANCE, NotesSessionOptions);
    ~NotesSession();
    NotesSession(const NotesSession &) = delete;
    NotesSession &operator=(const NotesSession &) = delete;
    bool Restore();
    void SetMaterialSelectionHandler(NativeMaterialSelectionHandler);
    std::optional<std::wstring> HandleMaterialSelection(const NativeMaterialRequest &);
    // Strict version 1, scope "notes". Returns the replies to post, in order,
    // or nullopt for an unrelated or invalid message (no side effects).
    std::optional<std::vector<std::wstring>> HandleMessage(const std::wstring &);
    std::wstring State() const;
    // The small desktop note is visible.
    bool Running() const;
    // The desktop note or the notes window is open; the shell keeps pumping.
    bool Active() const;
    // Opens (or focuses) the full notes window. Never in verification.
    bool OpenWindow();
    // Calendar link: "YYYY-MM-DD" days that currently own a note.
    std::vector<std::string> DatedDays() const;
    // Opens the newest note of that day, creating an empty dated note when the day has none.
    bool OpenNoteForDay(const std::string &day);
    // In-page work log: returns the newest note id of that day, creating an empty
    // dated note when the day has none. Does not open the notes window.
    std::string PrepareDayNote(const std::string &day);
    // Calendar work log: opens the small native editor for that day's note
    // (creating the dated note when needed). No manager page or notes window.
    bool EditDayNote(const std::string &day);
    // One-line preview of that day's newest note body (UTF-8, empty when none).
    std::string DayNotePreview(const std::string &day) const;
    // Work-progress list for the calendar: snapped rows, plus open/edit/create actions.
    std::vector<core::progress::Row> ProgressRows() const;
    void ToggleProgress(const std::string &id);
    void EditProgress(const std::string &id);
    void CreateProgress();
    // Today ("YYYY-MM-DD") used to date a new progress entry.
    std::string Today() const;
    HWND Handle() const;
    const notes::NotesState &Snapshot() const;
    void Shutdown();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace lume::shell
