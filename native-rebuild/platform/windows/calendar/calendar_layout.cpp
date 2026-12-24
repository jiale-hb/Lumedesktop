#include "platform/windows/calendar/calendar_layout.h"
#include <algorithm>
#include <cmath>
namespace lume::platform::windows {
namespace {
void Cells(CalendarLayout& l,int rows) noexcept {
    const float column=l.days.width/7,row=l.days.height/static_cast<float>(rows);
    for(int i=0;i<42;++i)
        l.cells[static_cast<std::size_t>(i)]=i<rows*7?CalendarRect{l.days.x+(i%7)*column,l.days.y+(i/7)*row,column,row}:CalendarRect{};
}
// The 320x152 strip (and anything lower than 200): the same two columns with
// their own type sizes; scaling the 480x260 design down would leave 8 px text.
CalendarLayout IslandStripLayout(float width,float height,int rows) noexcept {
    CalendarLayout l;l.strip=true;
    const float k=std::clamp(std::min(width/320.f,height/152.f),1.f,1.3f);
    const float pad=12*k,gap=12*k,w=std::max(0.f,width-2*pad),h=std::max(0.f,height-2*pad);
    const float left=(w-gap)*.34f,right=w-gap-left,x=pad+left+gap,nav=16*k;
    l.content={pad,pad,w,h};l.summary={pad,pad,left,h};
    l.header={x,pad,right,18*k};
    l.next={x+right-nav,pad,nav,18*k};
    l.previous={l.next.x-nav-2*k,pad,nav,18*k};
    l.islandToday={l.previous.x-36*k,pad+k,32*k,16*k};
    l.title={x,pad,std::max(0.f,l.islandToday.x-x-3*k),18*k};
    l.weekdays={x,pad+21*k,right,12*k};
    l.days={x,l.weekdays.Bottom()+2*k,right,std::max(0.f,l.content.Bottom()-l.weekdays.Bottom()-2*k)};
    Cells(l,rows);
    const float row=l.days.height/static_cast<float>(rows);
    l.monthFont=13*k;l.yearFont=11*k;l.weekdayFont=9*k;l.dayFont=std::clamp(l.days.height/6*.68f,10*k,13*k);
    l.summaryFont=38*k;l.numberDiameter=std::min({row-1.5f,right/7-2,18*k});
    l.summaryLunarFont=10*k;l.summaryRemainingFont=9.5f*k;l.cornerRadius=22;
    l.compactPicker=true;
    // The month picker is a window of its own and may reach below the strip.
    const float pw=std::min(304.f,width-24.f);
    l.picker={std::clamp(x,12.f,std::max(12.f,width-pw-12)),l.header.Bottom()+4*k,pw,203};
    return l;
}
CalendarLayout IslandLayout(float width,float height,int rows) noexcept {
    if(height<200)return IslandStripLayout(width,height,rows);
    CalendarLayout l;
    const float scale=std::clamp(std::min(width/480.f,height/260.f),.66f,2.f);
    const float pad=20*scale,gap=18*scale,w=std::max(0.f,width-2*pad),h=std::max(0.f,height-2*pad);
    const float left=(w-gap)*.36f,right=w-gap-left,x=pad+left+gap;
    l.content={pad,pad,w,h};l.summary={pad,pad,left,h};
    l.header={x,pad,right,28*scale};
    const float nav=24*scale;
    l.next={x+right-nav,pad,nav,28*scale};
    l.previous={l.next.x-nav-5*scale,pad,nav,28*scale};
    l.islandToday={l.previous.x-53*scale,pad+3*scale,48*scale,22*scale};
    l.title={x,pad,std::max(0.f,l.islandToday.x-x-5*scale),28*scale};
    l.weekdays={x,pad+36*scale,right,18*scale};
    l.days={x,l.weekdays.Bottom()+7*scale,right,std::max(0.f,l.content.Bottom()-l.weekdays.Bottom()-7*scale)};
    Cells(l,rows);
    // A narrow island has room to spare in each cell: let the day numbers use it.
    const float unit=std::min(l.days.height/6,right/7);
    l.monthFont=21*scale;l.yearFont=17*scale;l.weekdayFont=12*scale;l.dayFont=std::max(14*scale,unit*.42f);
    l.summaryFont=58*scale;l.numberDiameter=std::min({std::max(28*scale,unit*.8f),l.days.height/6-2*scale,right/7-2*scale});
    l.summaryLunarFont=13*scale;l.summaryRemainingFont=12*scale;l.cornerRadius=22*scale;
    l.compactPicker=height<=360||width<=360;
    const float pw=std::min(304.f,width-24.f),ph=l.compactPicker?203.f:231.f;
    l.picker={std::clamp(x,12.f,width-pw-12),std::min(l.header.Bottom()+5*scale,height-ph-1),pw,ph};
    return l;
}
// The todo theme keeps its schedule panes always open, so the agenda toggle does not apply.
CalendarLayout BoardLayout(float width,float height,float titleWidth,calendar::BoardView view,int rows) noexcept {
    CalendarLayout l;
    const bool compact=width<=560||height<=400;
    const float px=compact?16.0f:22.0f,pt=compact?14.0f:20.0f,pb=compact?12.0f:18.0f;
    const float w=std::max(0.0f,width-2*px-2),h=std::max(0.0f,height-pt-pb-2),x=px+1,y=pt+1;
    l.content={x,y,w,h};
    const bool all=view==calendar::BoardView::All;
    // Too narrow for two columns: 全 keeps the schedule and drops the month.
    const bool single=width<460;
    const float rw=single?0.0f:std::clamp(w*.46f,180.0f,380.0f),gap=single?0.0f:compact?14.0f:24.0f,rx=x+w-rw,lw=std::max(0.0f,w-rw-gap);
    l.monthFont=15;l.yearFont=15;l.weekdayFont=12;l.dayFont=compact?13.0f:15.0f;l.numberDiameter=compact?24.0f:28.0f;
    // Header: the selected day, the view switcher, new (outside 全) and today.
    l.boardHeading={x,y,lw,54};
    l.boardToday={x+lw-52,y+3,52,26};
    constexpr float segment=34;
    float segX=l.boardToday.x-36-4*segment,segY=y+3,top=y+(compact?62.0f:70.0f);
    if(segX<x+150){segX=x;segY=y+58;top=segY+26+(compact?8.0f:12.0f);}
    for(int i=0;i<4;++i)l.boardViews[static_cast<std::size_t>(i)]={segX+static_cast<float>(i)*segment,segY,segment,26};
    if(titleWidth<=0)titleWidth=96;
    if(!single){
        l.header={rx,y,rw,32};
        titleWidth=std::clamp(titleWidth+8,0.0f,std::max(0.0f,rw-68));
        l.previous={rx,y+1,30,30};l.next={rx+rw-30,y+1,30,30};
        l.title={rx+(rw-titleWidth)/2,y+1,titleWidth,30};
    }else if(!all){
        titleWidth=std::clamp(titleWidth+8,0.0f,std::max(0.0f,w-68));
        l.previous={x,top,30,30};l.next={x+w-30,top,30,30};
        l.title={x+(w-titleWidth)/2,top,titleWidth,30};
        top+=38;
    }
    if(all){
        const float bottom=height>=380?std::clamp(h*.22f,88.0f,140.0f):0;
        l.boardUpcoming={x,l.content.Bottom()-bottom,w,bottom};
        const float upper=bottom>0?l.boardUpcoming.y-14:l.content.Bottom();
        if(!single){
            l.weekdays={rx,y+38,rw,20};
            l.days={rx,l.weekdays.Bottom()+4,rw,std::max(0.0f,upper-l.weekdays.Bottom()-4)};
            Cells(l,rows);
        }
        const float card=compact?64.0f:76.0f;
        l.boardNext={x,top,lw,card};
        // The day schedule (heading, work-log entry and its preview, to-do rows)
        // keeps a guaranteed minimum; the progress block takes what remains above
        // the upcoming list and only appears when that leaves it a usable height.
        const float dayY=l.boardNext.Bottom()+14;
        const float dayMin=96.0f;
        float dayBottom=upper;
        const float remaining=upper-dayY-dayMin-8.0f;
        // The 620+ px boards (default 820x500) get the block; tiny boards keep
        // the schedule only rather than squeezing both.
        if(remaining>=72.0f&&height>=480.0f){
            const float block=std::clamp(remaining*0.62f,72.0f,150.0f);
            l.progressBox={x,upper-block,lw,block};
            dayBottom=l.progressBox.y-14;
        }
        l.boardDay={x,dayY,lw,std::max(0.0f,dayBottom-dayY)};
    }else{
        l.boardBody={x,top,w,std::max(0.0f,l.content.Bottom()-top)};
        if(view==calendar::BoardView::Month){
            l.weekdays={x,top,w,20};
            l.days={x,top+22,w,std::max(0.0f,l.content.Bottom()-top-22)};
            Cells(l,6);  // The month view draws every week as a ruled row.
        }
    }
    l.create={l.boardToday.x-32,y+2,28,28};
    l.compactPicker=width<=360||height<=360;
    const float pw=std::min(304.0f,std::max(0.0f,width-40));
    l.picker={std::clamp(l.title.x+l.title.width/2-pw/2,1.0f,std::max(1.0f,width-pw-1)),l.title.Bottom()+6,pw,l.compactPicker?203.0f:231.0f};
    l.picker.height=std::min(l.picker.height,std::max(0.0f,height-l.picker.y-1));
    l.cornerRadius=std::max(22.0f,std::min(width*0.064705882353f,height*0.061111111111f));
    return l;
}
}  // namespace
CalendarLayout CalculateCalendarLayout(calendar::Theme theme,float width,float height,float titleWidth,bool agendaOpen,calendar::BoardView view,int rows) noexcept {
    rows=std::clamp(rows,4,6);
    if(calendar::IsSquare(theme)){
        // Nothing to click: the square themes only show today.
        CalendarLayout l;l.content={0,0,width,height};l.cornerRadius=22;return l;
    }
    if(theme==calendar::Theme::Island)return IslandLayout(width,height,rows);
    if(theme==calendar::Theme::Todo) return BoardLayout(width,height,titleWidth,view,rows);
    CalendarLayout l;
    const bool split=theme!=calendar::Theme::Spacious;
    // One continuous scale instead of breakpoints: t runs from the smallest
    // window (320x240) to the reference one (820x500), and past the reference
    // g enlarges everything in proportion.
    const float t=std::clamp(std::min((width-320)/500,(height-240)/260),0.0f,1.0f);
    const float g=std::clamp(std::min(width/820,height/500),1.0f,1.5f);
    const auto mix=[&](float compact,float regular){return (compact+(regular-compact)*t)*g;};
    // Below 240 high the frame closes up towards the 320x152 strip: u is 0
    // there and 1 from 240 on, where everything is as it was.
    const float u=std::clamp((height-152)/88,0.0f,1.0f);
    l.strip=u<1;
    const auto low=[&](float strip,float compact){return strip+(compact-strip)*u;};
    const float px=mix(12,split?26.0f:28.0f),pt=mix(low(9,12),24),pb=mix(low(8,10),20),wh=mix(low(12,16),24);
    const float gap=mix(low(2,3),split?8.0f:10.0f),colgap=mix(low(10,8),22),hh=mix(low(20,30),split||agendaOpen?48.0f:52.0f);
    l.monthFont=split?mix(low(12.5f,15),22):mix(low(13,18),34);l.yearFont=split?l.monthFont:mix(low(10.5f,11.5f),18);
    l.weekdayFont=mix(low(9,10.5f),split?13.0f:14.0f);l.titleGap=mix(4,12);
    l.summaryFont=mix(low(40,48),140);l.summaryLunarFont=mix(low(10,11),16);l.summaryRemainingFont=mix(low(9,10),14);
    l.summaryGap=mix(low(2,10),40);l.summaryLineGap=mix(low(1,4),9);l.summaryBottomPadding=mix(0,20);
    const float w=std::max(0.0f,width-2*px-2),h=std::max(0.0f,height-pt-pb-2),x=px+1,y=pt+1;
    l.content={x,y,w,h}; l.header={x,y,w,hh};
    const float left=split?std::max(0.0f,(w-colgap)/2.35f):0;
    const float agendaWidth=agendaOpen?std::max(110.0f,std::floor(w*.29f*64)/64):0;
    const float dx=agendaOpen?x:split?x+left+colgap:x;
    const float dw=agendaOpen?w-agendaWidth-mix(8,20):split?w-left-colgap:w;
    l.weekdays={dx,y+hh+gap,dw,wh};
    l.days={dx,l.weekdays.Bottom()+gap,dw,std::max(0.0f,l.content.Bottom()-l.weekdays.Bottom()-gap)};
    if(split&&!agendaOpen) l.summary={x,l.weekdays.y,left,l.content.Bottom()-l.weekdays.y};
    if(agendaOpen)l.agenda={l.content.Right()-agendaWidth,l.weekdays.y,agendaWidth,l.content.Bottom()-l.weekdays.y};
    // What a day cell holds follows the cell itself, measured on a six-row
    // month so that sizes do not change from month to month. The number and
    // its caption always fit: 27 is the row height of the smallest window.
    const float unit=std::min(l.days.height/6,dw/7*1.05f);
    if(split&&!agendaOpen) {
        // A narrow, tall window would pull the rows far apart. Keep the grid's
        // proportions and centre it on the same axis as the summary beside it.
        const float surplus=l.days.height-std::min(l.days.height,static_cast<float>(rows)*dw/7*1.6f);
        l.weekdays.y+=surplus/2;l.days.y+=surplus/2;l.days.height-=surplus;
    }
    const float tu=std::clamp((unit-27)/32,0.0f,std::min(1.0f,t+.35f)),gu=std::clamp(unit/61,1.0f,g*1.2f);
    // A row lower than 27 has no room for the caption: su runs from the
    // strip's 15 px row, where the number stands alone, up to that row. It
    // follows the row height alone, so a narrow window of full height keeps
    // its captions as before.
    const float su=std::clamp((l.days.height/6-15)/12,0.0f,1.0f);
    const auto cell=[&](float compact,float regular){return (compact+(regular-compact)*tu)*gu;};
    const auto small=[&](float strip,float compact){return strip+(compact-strip)*su;};
    l.dayFont=cell(small(10.5f,13),split?21.0f:22.0f);l.numberDiameter=cell(small(14,18),34);
    l.lunarHeight=su<1?0:cell(9,16);l.dayGap=cell(0,2);
    l.lunarFont=cell(8,split?10.0f:11.0f);l.badge=std::min(cell(11,16),dw/7*.3f);
    // Spacious frames the number with its caption, Split rings the number alone.
    l.highlightSize=split?l.numberDiameter+2*gu:l.numberDiameter+l.dayGap+l.lunarHeight;
    const float nav=mix(low(16,22),34),hgap=mix(low(3,4),10);
    l.navScale=nav/34;
    if(titleWidth<=0) titleWidth=split?105.203125f*l.monthFont/22:123.015625f*l.monthFont/34;
    titleWidth=std::clamp(titleWidth,0.0f,std::max(0.0f,w-nav*2-hgap*3));
    l.previous={x,y+(hh-nav)/2,nav,nav};
    const float titleHeight=split?mix(low(18,26),40):hh;
    l.title={x+nav+hgap,y+(hh-titleHeight)/2,titleWidth,titleHeight};
    l.next={l.title.Right()+hgap,y+(hh-nav)/2,nav,nav};
    // Classic and spacious keep a month-navigation-only header. Empty action
    // rectangles also remove their old pointer targets.
    l.compactPicker=width<=360||height<=360;
    const float pickerWidth=std::min(304.0f,split?width-40:w);
    l.picker={x,y+hh+(l.compactPicker?6.0f:8.0f),pickerWidth,l.compactPicker?203.0f:231.0f};
    // The month picker is a window of its own: on a strip it reaches below.
    if(!l.strip)l.picker.height=std::min(l.picker.height,std::max(0.0f,height-l.picker.y-1));
    l.cornerRadius=std::max(22.0f,std::min(width*0.064705882353f,height*0.061111111111f));
    Cells(l,split?rows:6);
    return l;
}
CalendarHit CalendarLayout::HitTest(float x,float y) const noexcept {
    if(previous.Contains(x,y)) return {CalendarHitKind::Previous,-1};
    if(title.Contains(x,y)) return {CalendarHitKind::Title,-1};
    if(next.Contains(x,y)) return {CalendarHitKind::Next,-1};
    if(create.Contains(x,y)) return {CalendarHitKind::Create,-1};
    if(list.Contains(x,y)) return {CalendarHitKind::List,-1};
    if(islandToday.Contains(x,y)) return {CalendarHitKind::Today,-1};
    if(boardToday.Contains(x,y)) return {CalendarHitKind::Today,-1};
    for(int i=0;i<4;++i) if(boardViews[static_cast<std::size_t>(i)].Contains(x,y)) return {CalendarHitKind::View,i};
    for(int i=0;i<42;++i) if(cells[static_cast<std::size_t>(i)].Contains(x,y)) return {CalendarHitKind::Day,i};
    return {};
}
CalendarRect CalendarLayout::Highlight(int index) const noexcept {
    if(index<0||index>=42) return {};
    auto r=cells[static_cast<std::size_t>(index)]; const auto w=std::min(highlightSize,r.width),h=std::min(highlightSize,r.height);
    return {r.x+(r.width-w)/2,r.y+(r.height-h)/2,w,h};
}
} // namespace lume::platform::windows
