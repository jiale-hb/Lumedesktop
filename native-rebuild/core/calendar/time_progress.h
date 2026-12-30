#pragma once
#include "core/calendar/calendar_date.h"
#include <algorithm>
#include <array>

namespace lume::calendar {
// Elapsed fractions of the local day, month and year, including leap days.
inline std::array<double,3> TimeProgress(Date date,int seconds) noexcept {
    if(!IsValidDate(date))return {};
    const double day=std::clamp(seconds,0,86400)/86400.;
    const int yearDays=DaysInMonth(date.year,2)==29?366:365;
    return {day,(date.day-1+day)/DaysInMonth(date.year,date.month),
        (DayOfYear(date)-1+day)/yearDays};
}
}  // namespace lume::calendar