#pragma once
#include "ui_display.hpp"
#include <algorithm>
#include <cmath>
namespace pxa::ui {
struct PixelRect {
    int x=0,y=0,width=0,height=0;
    bool contains(int px,int py)const noexcept{return width>0&&height>0&&px>=x&&py>=y&&
        int64_t(px)-x<width&&int64_t(py)-y<height;}
};
// Side gestures constrain edge controls, not the centering of a whole page.
enum class GestureAvoidance : std::uint8_t { bottom, all, none };
// A conservative rectangle entirely inside the safe region and panel outline.
// Use for fixed HUD groups; the world/background can still fill the panel.
inline PixelRect safe_rectangle(const DisplayMetrics& d,
    GestureAvoidance gestures=GestureAvoidance::bottom) noexcept {
    const int w=int(std::min(d.width,65535u)),h=int(std::min(d.height,65535u));
    auto inset=[&](unsigned corner){float radius=std::min(float(d.corners[corner]),float(std::min(w,h))/2);
        if(d.shape==2)radius=float(std::min(w,h))/2;
        return int(std::ceil(radius*(1.f-.70710678118f)));};
    int l=std::max(inset(0),inset(3)),r=std::max(inset(1),inset(2));
    int t=std::max(inset(0),inset(1)),b=std::max(inset(2),inset(3));
    if(d.shape==2){const int side=std::min(w,h);
        l+=(w-side)/2;r+=(w-side+1)/2;t+=(h-side)/2;b+=(h-side+1)/2;}
    // Insets are absolute panel margins, including any circular letterboxing.
    // Honour them exactly; silently clamping to a third can place controls in
    // an unsafe area. A fully consumed safe region is explicitly empty.
    l=std::max(l,int(std::min(d.safe.left,uint32_t(w))));
    r=std::max(r,int(std::min(d.safe.right,uint32_t(w))));
    t=std::max(t,int(std::min(d.safe.top,uint32_t(h))));
    b=std::max(b,int(std::min(d.safe.bottom,uint32_t(h))));
    l=std::max(l,int(std::min(d.system_bars.left,uint32_t(w))));
    r=std::max(r,int(std::min(d.system_bars.right,uint32_t(w))));
    t=std::max(t,int(std::min(d.system_bars.top,uint32_t(h))));
    b=std::max(b,int(std::min(d.system_bars.bottom,uint32_t(h))));
    if(gestures!=GestureAvoidance::none)
        b=std::max(b,int(std::min(d.system_gestures.bottom,uint32_t(h))));
    if(gestures==GestureAvoidance::all) {
        l=std::max(l,int(std::min(d.system_gestures.left,uint32_t(w))));
        r=std::max(r,int(std::min(d.system_gestures.right,uint32_t(w))));
        t=std::max(t,int(std::min(d.system_gestures.top,uint32_t(h))));
    }
    return {l,t,std::max(0,w-l-r),std::max(0,h-t-b)};
}
inline PixelRect safe_span(const DisplayMetrics& display, int top, int bottom,
    GestureAvoidance gestures=GestureAvoidance::bottom) noexcept {
    auto flat=display;
    flat.corners={};
    flat.shape=0;
    const auto margins=safe_rectangle(flat,gestures);
    if (top < margins.y || bottom > margins.y + margins.height || bottom <= top) return {};
    const int width=int(std::min(display.width,65535u));
    const int height=int(std::min(display.height,65535u));
    const int side=std::min(width,height);
    const bool round=display.shape==2;
    const int panel_top=round ? (height-side)/2 : 0;
    const int panel_bottom=round ? panel_top+side : height;
    if (top < panel_top || bottom > panel_bottom) return {};
    auto inset=[&](unsigned corner,int depth) {
        const double radius=round ? side/2.0 : std::min(double(display.corners[corner]),side/2.0);
        if (depth >= radius) return 0;
        return int(std::ceil(radius-std::sqrt(depth*(2*radius-depth))));
    };
    const int upper=top-panel_top, lower=panel_bottom-bottom;
    const int origin=round ? (width-side)/2 : 0;
    const int left=std::max(margins.x,origin+std::max(inset(0,upper),inset(3,lower)));
    const int right=std::min(margins.x+margins.width,
        (round ? origin+side : width)-std::max(inset(1,upper),inset(2,lower)));
    return {left,top,std::max(0,right-left),bottom-top};
}

inline DisplayMetrics scale_display(DisplayMetrics d,uint32_t width,uint32_t height) noexcept {
    const auto x=[&](uint32_t n){return d.width?uint32_t(uint64_t(n)*width/d.width):0;};
    const auto y=[&](uint32_t n){return d.height?uint32_t(uint64_t(n)*height/d.height):0;};
    d.safe={x(d.safe.left),y(d.safe.top),x(d.safe.right),y(d.safe.bottom)};
    d.system_bars={x(d.system_bars.left),y(d.system_bars.top),x(d.system_bars.right),y(d.system_bars.bottom)};
    d.system_gestures={x(d.system_gestures.left),y(d.system_gestures.top),x(d.system_gestures.right),y(d.system_gestures.bottom)};
    for(auto& radius:d.corners)radius=std::min(x(radius),y(radius));
    d.density_q16=d.height?uint32_t(std::min(uint64_t(UINT32_MAX),
        uint64_t(d.density_q16)*height/d.height)):65536;
    d.width=width;d.height=height;return d;
}
} // namespace pxa::ui
