#pragma once
#include "platform/windows/calendar/calendar_layout.h"
#include "core/calendar/calendar_model.h"
#include "core/calendar/calendar_settings.h"
#include "platform/windows/calendar/calendar_todo_view.h"
#include "core/progress/progress_store.h"
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace lume::platform::windows {
struct CalendarBitmap { unsigned width=0,height=0; std::vector<std::uint32_t> pixels; };
struct CalendarWeather {
    bool available=false,failed=false,isDay=true,hasRange=false;
    int temperature=0,low=0,high=0,code=0;
    std::wstring condition;
};
struct CalendarRenderState {
    CalendarWeather weather;
    int focus=-1; bool keyboardFocus=false,pickerVisible=false; unsigned alignedEdges=0; int hover=-1;
    bool agendaOpen=false,todoAvailable=false,materialReady=false;
    // Whose corner radius the panel takes (glass_scope.h); 3 is the calendar's own.
    uint32_t glassScope=3;
    int pressedNavigation=-1;
    float agendaScroll=0;
    // Day/week views of the todo theme: scrolled DIPs, or negative to start near the first event.
    float boardScroll=-1;
    // 全 view: the day's schedule and the upcoming list scroll on their own.
    float boardDayScroll=0,boardUpcomingScroll=0,boardProgressScroll=0;
    // 日/周: Ctrl+wheel zoom of the hour height.
    float boardZoom=1;
    // 月: each day cell scrolls its own items; reset when the month changes.
    std::array<float,42> cellScroll{};
    calendar::Date cellScrollMonth{};
    int agendaFocus=-1;
    const CalendarTodoView* todos=nullptr;
    const todo::ILocalTimePort* time=nullptr;
    // Dated notes ("work log" days); a cell on one of these days shows an amber marker.
    const std::vector<calendar::Date>* noteDays=nullptr;
    // Body preview of the day's newest note, keyed by "YYYY-MM-DD".
    const std::map<std::string,std::wstring>* noteTexts=nullptr;
    todo::Millis now=0;
    std::wstring todoStatus;
    // Work-progress list (进度表) for the todo theme's left panel; newest entry
    // preview text per row, parallel to the row list.
    const std::vector<core::progress::Row>* progress=nullptr;
    const std::vector<std::wstring>* progressTexts=nullptr;
};
struct CalendarPickerRenderState { int year=2026,month=1,focus=3; bool editing=false; std::wstring draft; calendar::Date selected,today; std::size_t caret=0; bool selectAll=false,materialReady=false,opaque=false; };
// Shared Segoe UI / YaHei UI foreground. WidgetMaterialRuntime composes native
// glass underneath; this bitmap also remains usable when capture is unavailable.
// Top-down premultiplied BGRA is suitable for UpdateLayeredWindow.
class CalendarRenderer final {
public:
    CalendarRenderer();
    ~CalendarRenderer();
    bool Initialize();
    bool Render(const calendar::Preferences&,const calendar::CalendarModel&,unsigned dpi,CalendarBitmap&,const CalendarRenderState& state={},CalendarLayout* layout=nullptr,CalendarAgendaLayout* agenda=nullptr);
    bool RenderPicker(const calendar::Preferences&,const CalendarPickerRenderState&,float width,float height,unsigned dpi,CalendarBitmap&);
private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace lume::platform::windows
