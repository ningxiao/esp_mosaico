#include "jiangnan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void jiangnan_static_scene(uint16_t *, int, const uint16_t *, int, bool, const uint16_t *);

static uint16_t ground[320 * 320], old[384 * 384], image[384 * 384 + 2];
static int hot(uint16_t px)
{
    return (px >> 11) > 20 && ((px >> 5) & 63) < 22 && (px & 31) < 12;
}

static void run(int side, bool lit)
{
    // Compare the two paths with the same snow, lamp, motif and background.
    const uint16_t rows[16] = {0xffff, 0x8001, 0x8001, 0xffff};
    uint16_t *now = image + 1;
    int n = side * side;
    image[0] = image[n+1] = 0x1234;
    int bodies = 0, passed = 0, glints = 0, lastx = 0;
    double last_center = 0;
    for (int t=0; t<RIVER_FRAMES; ++t) {
        jiangnan_static_scene(old,side,ground,t,lit,rows);
        jiangnan_render(now,side,ground,t,lit,rows);
        int changed=0, on_moon=0, red=0, trail=0, sx=0;
        int weight=0, sum=0;
        for (int i=0; i<n; ++i) {
            if (now[i] == old[i]) continue;
            int x = i%side * 320 / side, y = i/side * 320 / side;
            ++changed;
            assert(x > 95 && y < 127);
            if ((x-221)*(x-221)+(y-59)*(y-59)<16*16) ++on_moon;
            // Track red paint on the moving sleigh, excluding golden sparks
            // and the deer. The silhouette centre should advance every sample.
            if (side == 320 && t >= 120 && t <= 154 && x >= 5 + 3*t/2 - 18 && x < 5 + 3*t/2 + 18) {
                int w = 2*(now[i]>>11) - ((now[i]>>5)&63);
                if (w>18) { sum += w*x; weight += w; }
            }
            if (hot(now[i]) && x<260) { ++red; sx+=x; }
            if (t>=130 && t<=150 && x>125 && x<178 && y>=65 && y<114 &&
                now[i]>>11 >= 22 && ((now[i]>>5)&63) > 28) ++trail;
        }
        if (side == 320 && t >= 120 && t <= 154) {
            assert(weight > 0);
            double center = (double)sum/weight;
            if (t > 120) assert(center > last_center+0.5 && center < last_center+2.5);
            last_center = center;
        }
        assert(image[0]==0x1234 && image[n+1]==0x1234);
        if (t==0 || t==RIVER_FRAMES-1) assert(!changed);
        if (t==99 || t==119 || t==143) {
            assert(on_moon>60);
            ++bodies;
        }
        if (t==143) assert(red>8);
        if (t==108 || t==125 || t==143 || t==158) {
            assert(red>8 && sx/red>lastx+10);
            lastx=sx/red;
            ++passed;
        }
        if (trail>1) ++glints;
        if (t==0 || t==143 || t==RIVER_FRAMES-1) {
            jiangnan_render(old,side,ground,t+RIVER_FRAMES,lit,rows);
            assert(!memcmp(old,now,n*sizeof(*now)));
        }
    }
    assert(bodies==3 && passed==4 && glints>=8);
}

int main(void)
{
    for (int i=0; i<320*320; ++i) ground[i]=0x10c5;
    for (int side=288; side<=384; side+=32) {
        run(side,true);
        run(side,false);
    }
    puts("Flight: three moon crossings, rightward motion, sparkling trail, occlusion, wraps and bounds OK");
}
