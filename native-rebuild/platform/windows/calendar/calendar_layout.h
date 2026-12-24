#pragma once
#include "core/calendar/calendar_types.h"
#include <array>
namespace lume::platform::windows {
// All geometry is DIP. No HWND, drawing objects or persisted state belongs here.
struct CalendarRect {
    float x=0,y=0,width=0,height=0;
    float Right() const noexcept { return x+width; }
    float Bottom() const noexcept { return y+height; }
    bool Contains(float px,float py) const noexcept { return px>=x&&py>=y&&px<Right()&&py<Bottom(); }
};
enum class CalendarHitKind { Blank,Previous,Title,Next,Create,List,Day,Today,View };
struct CalendarHit { CalendarHitKind kind=CalendarHitKind::Blank; int day=-1; };
struct CalendarLayout {
    CalendarRect content,header,weekdays,days,summary,agenda,previous,title,next,create,list,picker,islandToday;
    // Todo theme ("待办日历"): date heading, today button, next-item card, the
    // selected day's schedule and the upcoming list below.
    CalendarRect boardHeading,boardToday,boardNext,boardDay,boardUpcoming;
    // 全 view: the work-progress ("进度") block between the schedule and upcoming lists.
    CalendarRect progressBox;
    // The 全/日/周/月 switcher, and the area the day/week/month views fill.
    std::array<CalendarRect,4> boardViews{};
    CalendarRect boardBody;
    std::array<CalendarRect,42> cells{};
    float cornerRadius=22,monthFont=34,yearFont=18,weekdayFont=14,dayFont=22,summaryFont=140;
    float lunarHeight=16,numberDiameter=34,dayGap=2,summaryBottomPadding=20,summaryLunarFont=16,summaryRemainingFont=14;
    // Details that follow the size of a day cell or of the frame, so that they
    // keep their proportions at every window size.
    float lunarFont=11,badge=16,highlightSize=52,titleGap=12,summaryGap=40,summaryLineGap=9,navScale=1;
    bool compactPicker=false;
    // Lower than the smallest full layout (the 320x152 strip): cells hold the
    // day number alone and the month picker reaches below the window.
    bool strip=false;
    CalendarHit HitTest(float x,float y) const noexcept;
    CalendarRect Highlight(int index) const noexcept;
};
// rows is the number of week rows the grid is divided into (4 to 6). Themes
// that hide other months' days pass the rows the month needs, so the grid
// always fills its area; cells past the last row are empty.
CalendarLayout CalculateCalendarLayout(calendar::Theme theme,float width,float height,float titleWidth=0,bool agendaOpen=false,
    calendar::BoardView view=calendar::BoardView::All,int rows=6) noexcept;
inline constexpr int CalendarIslandTodayFocus=47;
enum CalendarEdge : unsigned { CalendarEdgeNone=0,CalendarEdgeLeft=1,CalendarEdgeRight=2,CalendarEdgeTop=4,CalendarEdgeBottom=8 };
} // namespace lume::platform::windows
