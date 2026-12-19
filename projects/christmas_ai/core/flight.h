// Local layer of the river scene. Positions are in eighths of a 320px grid.
#pragma once
#include "flight_art.h"

static inline int grid(canvas c, int x)
{
    return (x * c.side + 160) / 320;
}

// Two 16-bit lanes each. Filter premultiplied colour, including the transparent
// margins, so fine antlers do not flicker or pick up a dark fringe on the moon.
typedef struct { uint32_t rb, ag; } sample_pair;

static inline sample_pair texel(unsigned argb)
{
    unsigned a = argb >> 12;
    a += a >> 3;  // 0..16
    unsigned r = (argb >> 8) & 15, g = (argb >> 4) & 15, b = argb & 15;
    return (sample_pair){(((r*2 + r/8) << 16) | (b*2 + b/8)) * a,
                         (65536u + g*4 + g/4) * a};
}

static inline sample_pair interpolate(sample_pair a, sample_pair b, unsigned f)
{
    return (sample_pair){a.rb*(8-f) + b.rb*f, a.ag*(8-f) + b.ag*f};
}

// Coverage is 0..1024. Even a fully lit green sample fits in one 16-bit lane.
static inline void composite(canvas c, int x, int y, sample_pair p)
{
    if ((unsigned)x >= (unsigned)c.side || (unsigned)y >= (unsigned)c.side) return;
    uint16_t *dst = c.pixels + y*c.side + x;
    unsigned bg = *dst, w = 1024 - (p.ag >> 16);
    unsigned rb = p.rb + (((bg >> 11) << 16) | (bg & 31))*w + 0x02000200u;
    unsigned g = (p.ag & 65535) + ((bg >> 5) & 63)*w + 512;
    *dst = (uint16_t)(((rb >> 26) << 11) | ((g >> 10) << 5) | ((rb >> 10) & 31));
}

// Retain one filtered scanline, never a second copy of a sprite or a frame.
static void sprite(canvas c, int x8, int y8, const uint16_t *data, int height)
{
    int x = x8/8, y = y8/8;
    if (x >= 320 || x+39 < 100) return;
    // The premultiplied sprite writes directly, bypassing paint().
    if (c.flight) include_rect(c.flight, x, y, x+40, y+height+1);
    sample_pair previous[39] = {0};
    unsigned fx = x8 & 7, fy = y8 & 7;
    int last_lo = 39, last_end = 0;
    for (int j=0; j<=height; ++j) {
        int lo=39, end=0;
        if (j<height) {
            lo = *data >> 8;
            end = *data++ & 255;
            if (!end) lo=39;
        }
        sample_pair left = {0};
        int stop = end > last_end ? end : last_end;
        for (int i=lo < last_lo ? lo : last_lo; i<=stop; ++i) {
            sample_pair s = {0};
            if (i>=lo && i<end) s=texel(*data++);
            sample_pair row = interpolate(s,left,fx);
            sample_pair p = interpolate(row,previous[i],fy);
            left = s;
            previous[i] = row;
            if (!(p.ag >> 16)) continue;
            if (c.side == 320) composite(c,x+i,y+j,p);
            else {
                for (int v=grid(c,y+j); v<grid(c,y+j+1); ++v)
                    for (int u=grid(c,x+i); u<grid(c,x+i+1); ++u)
                        composite(c,u,v,p);
            }
        }
        last_lo=lo;
        last_end=end;
    }
}

// One and a half pixels per sample until the whole team clears the moon.
static inline int sled_x(int t)
{
    int exit = t > 158 ? t-158 : 0;
    return 40 + 12*t + exit*exit/10;
}

static inline int altitude(int x)
{
    int rise = x < 1280 ? 1280-x : 0;
    return 480 + (1760-x)*23/100 + rise*rise/8800;
}

// Smooth, phase-shifted bob with a period of 80 samples.
static inline int lift(int t)
{
    int p = t % 40;
    int v = (p*(40-p)+12)/25;
    return (t/40) % 2 ? -v : v;
}

static inline int sled_y(int x, int t)
{
    return altitude(x) + lift(t+6);
}

// Use the same fractional anchors as the sprites.
static void tether(canvas c, int x, int y, int u, int v)
{
    int start=grid(c,(x+4)/8), length=grid(c,(u+4)/8)-start;
    int y0=grid(c,4*y), dy=grid(c,4*v)-y0;
    for (int i=0; i<length; ++i) {
        if (start+i < grid(c,85)) continue;
        int h=y0 + dy*i/length + 224*i*(length-i)/(length*length);
        paint(c,start+i,h/32,RGB(0xf2b759), (32-h%32)*3/4);
        paint(c,start+i,h/32+1,RGB(0xf2b759), (h%32)*3/4);
    }
}

static void glint(canvas c, int u, int v, int strength)
{
    // A soft amber halo and thin, brighter diffraction spikes.
    for (int dy=-3; dy<=3; ++dy) {
        for (int dx=-3; dx<=3; ++dx) {
            int d=dx*dx+dy*dy;
            if (d<11) paint(c,u+dx,v+dy,RGB(0xff8a24),strength*(11-d)/28);
        }
    }
    for (int i=1; i<=4; ++i) {
        int a=strength*(5-i)/5;
        paint(c,u+i,v,RGB(0xffce64),a);
        paint(c,u-i,v,RGB(0xffce64),a);
        paint(c,u,v-i,RGB(0xffeca4),a);
        paint(c,u,v+i,RGB(0xffeca4),a);
    }
    paint(c,u,v,RGB(0xfffcd8),strength);
}

static void stardust(canvas c, int t)
{
    // Birth positions are stable across seeks. Emit three particles per frame
    // over the same 1.5 s tail and interpolate their brightness at 30 Hz.
    for (int age=0; age<45 && age<=t; ++age) {
        int birth=t-age;
        int x8=sled_x(birth);
        if (x8 < 85*8 || x8 > 358*8) continue;
        int y=(sled_y(x8,birth)+4)/8 + 11 + age*age/297;
        int x=(x8+4)/8 - 12 - age*3/10;
        int fade=45-age;
        if (t>225) fade=fade*(239-t)/14;
        unsigned seed=(unsigned)(birth+1)*2654435761u;
        if (age<30) {
            for (int k=0; k<2; ++k) {
                int u=grid(c,x+k), v=grid(c,y);
                int heat=(30-age)*fade/48;
                paint(c,u,v,RGB(0xffcd65),heat);
                paint(c,u,v+1,RGB(0xff8b36),heat/2);
                paint(c,u,v-1,RGB(0xffa938),heat/2);
            }
        }
        for (int particle=0; particle<3; ++particle) {
            seed=seed*1664525u+1013904223u;
            int dx=(int)((seed>>16)&15)-8;
            int dy=(int)((seed>>24)&31)-16;
            int u=grid(c,x+dx*(age+7)/40), v=grid(c,y+dy*(age+5)/68);
            int beat=(age+(int)(seed>>27))%24;
            int peak=12-abs(12-beat);
            int a=fade*(31+peak*peak)/142;
            if (a>32) a=32;
            if (!a) continue;
            if (particle==0 && birth%8==0)
                glint(c,u,v,a>21 ? 32 : a*3/2);
            else
                paint(c,u,v,peak>=8 ? RGB(0xfff9c7) : RGB(0xffb646),a);
        }
    }
}

static void fly(canvas c, int t)
{
    if (t<12 || t>=239) return;
    stardust(c,t);
    int x=sled_x(t);
    if (x>=340*8) return;
    int y=sled_y(x,t), a=x+37*8, b=x+67*8;
    int ya=altitude(a)+lift(t+12)+lift(t*5)/2;
    int yb=altitude(b)+lift(t+17)+lift(t*5+20)/2;
    tether(c,x+56,y-24,a+32,ya-8);
    tether(c,a+32,ya-8,b+32,yb-8);
    sprite(c,b-120,yb-104,stag+stag_offset[(t+4)%16],26);
    sprite(c,a-120,ya-104,stag+stag_offset[t%16],26);
    sprite(c,x-152,y-120,cutter+cutter_offset[(t/9)%2],30);
    paint(c,grid(c,(b+4)/8+11),grid(c,(yb+4)/8-6),RGB(0xff4630),32);
}
