// Offline miniature artwork. Only the packed, antialiased scanlines go to flash.
#include <cairo.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define PI 3.14159265358979323846
enum { STRIDE=16 };
enum { INK=0x331924, GOLD=0xffc263, CREAM=0xffefcd, RED=0xc51920 };
static cairo_t *pen;
static void color(int rgb) {
    cairo_set_source_rgb(pen, (rgb>>16)/255., ((rgb>>8)&255)/255., (rgb&255)/255.);
}
static void stroke(int rgb, double w) {
    color(rgb);
    cairo_set_line_width(pen,w);
    cairo_stroke(pen);
}
static void fill(int rgb, int outline, double w) {
    color(rgb);
    cairo_fill_preserve(pen);
    stroke(outline,w);
}
static void oval(double x, double y, double rx, double ry, int rgb) {
    cairo_save(pen);
    cairo_translate(pen,x,y);
    cairo_scale(pen,rx,ry);
    cairo_arc(pen,0,0,1,0,2*PI);
    color(rgb);
    cairo_fill(pen);
    cairo_restore(pen);
}
#define M(x,y) cairo_move_to(pen,x,y)
#define L(x,y) cairo_line_to(pen,x,y)
#define C(a,b,c,d,e,f) cairo_curve_to(pen,a,b,c,d,e,f)
static void gift(int x, int y, int rgb) {
    cairo_rectangle(pen,x,y,5,5);
    fill(rgb,INK,.65);
    M(x+2,y+4); L(x+2,y-1); M(x,y+1); L(x+5,y+1);
    stroke(GOLD,1);
}

// A lacquered red cutter. The back rail, parcels, rider and front rail overlap.
static void santa(int pose) {
    cairo_translate(pen,19,15);
    cairo_rotate(pen,-.185);
    cairo_translate(pen,-19,-15);
    M(5,14); L(11,22); L(31,21); L(32,11);
    fill(0x5c1722,INK,1.6);
    oval(11,13,7,6,0x8c2719);
    gift(6,9,0x27604c); gift(10,7,0xd4421d); gift(12,11,0x425769);
    // Hood and beard bob gently with the suspension.
    cairo_save(pen);
    cairo_translate(pen,0,pose*.65);
    oval(19,13,6,7,INK);
    oval(19,13,5.4,6,RED);
    oval(17,12,2.6,3.4,0xeb3722);
    oval(21,7,4.6,4.6,0x67362b);
    oval(21,7,4.1,4.2,CREAM);
    oval(22.5,7.4,2.8,2.7,0xffb371);
    M(17,5); C(18,0,23,0,25,5); L(20,6);
    C(17,4,14,4+pose,12,4+pose); C(14,2,17,1,19,2);
    fill(0xd12424,0x782326,.55);
    M(17,5.9); C(20,4,24,4.4,25,5.5); stroke(CREAM,1.7);
    oval(12,4+pose,1.55,1.55,CREAM);
    oval(23.4,6.8,.6,.65,INK);
    oval(25,8,1.15,1,0xfd8351);
    M(20,8); C(23,10,24,8,25,9); C(27,11,25,14,24+pose,14);
    C(21,13,19,12,20,8); fill(CREAM,0xe3bd90,.5);
    M(18,12); C(19,16,22,16,26,14); stroke(0x801120,4);
    M(18,12); C(19,15,22,15,25,14); stroke(0xf43321,2.7);
    M(24,13); L(25,15.5); stroke(CREAM,1.5);
    oval(26,13.6,1.4,1.35,INK);
    cairo_restore(pen);
    M(11,20); L(13,25); M(25,20); L(27,25);
    stroke(0xce7934,1.6);
    M(4,24); C(6,26,9,26,13,26); L(29,26); C(38,26,37,19,33,21);
    cairo_set_line_width(pen,2.4); color(INK); cairo_stroke_preserve(pen);
    stroke(GOLD,1.15);
    M(3,13); C(11,12,9,17,17,17); L(25,17);
    C(28,17,28,10,34,13); C(32,15,34,21,29,22); L(12,22);
    C(5,22,9,15,3,13); fill(0x91101d,INK,1.4);
    M(3,13); C(10,11.5,10,17,17,17); L(25,17); C(28,17,29,10,34,13);
    stroke(GOLD,1.4);
    M(12,19); C(15,21,27,21,30,18); stroke(0xe4311b,1.7);
    M(10,21); C(16,23,29,23,31,20); stroke(0xffac3b,1);
    oval(22,19.5,1.2,1.2,CREAM);
}

// A gallop folds forelegs under the chest, then extends them for the next stride.
// Stifle and hock bend in opposite directions. The hind pair trails the forelegs.
static void leg(double x, double y, double angle, int fore, int near) {
    double swing=cos(angle), fold=.5+.5*sin(angle);
    double kx=x+(fore?2.8:2.3)*swing+(fore?0:1.3);
    double ky=y+3.9-fabs(swing)*2;
    double hx=kx+3.7*swing-(fore?3:1.4)*fold;
    double hy=ky+2.5-1.6*fabs(swing)-1.6*fold;
    double fx=hx+2.0*swing-.8*fold;
    double fy=hy+.9+.6*fold;
    int coat=near?0x88411f:0x46252a;
    M(x,y); L(kx,ky); L(hx,hy); L(fx,fy);
    cairo_set_line_width(pen,1.7); color(0x35181a); cairo_stroke_preserve(pen);
    stroke(near?0xd18136:0x8b4928,.95);
    M(x,y); L(kx,ky); stroke(coat,2.1);
    oval(fx,fy,.9,.7,INK);
}
static void deer(int pose) {
    const double a=pose*2*PI/STRIDE;
    cairo_translate(pen,15,13);
    cairo_rotate(pen,-.17+.045*sin(a));
    cairo_translate(pen,-15,-13);
    leg(10,14,a+PI+.8,0,0);
    leg(18,14,a+.85,1,0);
    M(9,12); L(5,10+sin(a)); L(7,13); L(10,14);
    fill(CREAM,0x813c1b,.75);
    M(7,14); C(7,8,14,13,17,11); L(20,7);
    L(23,8); C(22,11,21,17,17,17); C(13,16,9,19,7,14);
    fill(0x7b351e,INK,.9);
    M(8,12); C(11,10.5,16,14,20,8); stroke(0xe7994e,1.05);
    M(11,16); C(15,16,19,17,21,12); stroke(0xe8b67b,1.2);
    leg(9,14,a+PI,0,1);
    leg(17,14,a,1,1);
    oval(10,13.8,2.4,2,0x954822);
    M(18,11); L(21,13); stroke(0xd3131a,1.9);
    oval(21,13,1,1,GOLD);
    cairo_translate(pen,0,cos(a)*.48);
    // Branched antlers silhouetted against the moon, rim-lit on the other side.
    M(21,8); C(19,5,15,8,12,2); M(15,5); L(15,1); M(18,6); L(18,2);
    M(22,7); C(21,4,23,3,22,1); M(21.7,4); L(20,2);
    cairo_set_line_width(pen,1.65); color(0x53261c); cairo_stroke_preserve(pen);
    stroke(0xe09646,.75);
    M(20,8); L(17,7); L(20,10); fill(0xb5682c,INK,.65);
    M(20,10); C(19,6,23,5,24,7); L(27.5,8.7);
    C(27,11,24,10.4,21,10.7); fill(0xa95b2a,INK,.9);
    M(22,10.6); L(26,10.2); stroke(CREAM,.85);
    oval(23.1,8.1,.7,.7,INK);
    oval(27.2,8.7,1,1,0x31181a);
}

static void emit(const char *name, int w, int h, int count, void (*draw)(int)) {
    enum { S=5 };
    printf("static const uint16_t %s[] = {\n",name);
    int offset[STRIDE+1]={0}, length=0;
    for(int phase=0;phase<count;phase++) {
        cairo_surface_t *s=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w*S,h*S);
        pen=cairo_create(s);
        cairo_scale(pen,S,S);
        cairo_set_line_cap(pen,CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(pen,CAIRO_LINE_JOIN_ROUND);
        draw(phase);
        if(cairo_status(pen)!=CAIRO_STATUS_SUCCESS) exit(1);
        cairo_surface_flush(s);
        const uint32_t *p=(const uint32_t *)cairo_image_surface_get_data(s);
        for(int y=0;y<h;y++) {
            int row[64]={0}, lo=w, hi=0;
            for(int x=0;x<w;x++) {
                unsigned a=0,r=0,g=0,b=0;
                for(int j=0;j<S;j++) for(int k=0;k<S;k++) {
                    uint32_t c=p[(y*S+j)*w*S+x*S+k];
                    a+=c>>24; r+=(c>>16)&255; g+=(c>>8)&255; b+=c&255;
                }
                unsigned alpha=(a+S*S*8)/(S*S*17);
                if(!alpha) continue;
                row[x]=(alpha<<12)|(((r*15+a/2)/a)<<8)|(((g*15+a/2)/a)<<4)|((b*15+a/2)/a);
                if(lo>x) lo=x;
                hi=x+1;
            }
            if(!hi) lo=0;
            printf("    0x%04x,",lo*256+hi);
            for(int x=lo;x<hi;x++) printf("0x%04x,",row[x]);
            printf("\n");
            length+=hi-lo+1;
        }
        offset[phase+1]=length;
        cairo_destroy(pen);
        cairo_surface_destroy(s);
    }
    printf("};\nstatic const uint16_t %s_offset[] = {",name);
    for(int i=0;i<count;i++) printf("%d,",offset[i]);
    printf("};\n");
}

int main(void) {
    puts("// Generated by make sleigh-art. Each row is [left:right) then ARGB4444 texels.\n#pragma once\n#include <stdint.h>");
    emit("cutter",38,30,2,santa);
    emit("stag",30,26,STRIDE,deer);
    return ferror(stdout);
}
