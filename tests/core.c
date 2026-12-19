#include <assert.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "theater.h"

static void check_swipes(void) {
    theater s = {ARRIVAL, 0, 1, 72, 19, 3, 24, 1};
    const int forward[] = {LIGHT_UP, CABIN, OUTSIDE, FIREWORKS, JIANGNAN, ARRIVAL};
    const int back[] = {JIANGNAN, FIREWORKS, OUTSIDE, CABIN, LIGHT_UP, ARRIVAL};
    theater expected = s;
    for (int direction = 1; direction >= -1; direction -= 2) {
        for (int i = 0; i < 6; ++i) {
            expected.scene = (direction == 1 ? forward : back)[i];
            assert(theater_apply(&s, "swipe", direction));
            assert(!memcmp(&s, &expected, sizeof s));
        }
    }
    const int bad[] = {INT_MIN, -2, 0, 2, INT_MAX};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        assert(!theater_apply(&s, "swipe", bad[i]));
        assert(!memcmp(&s, &expected, sizeof s));
    }
    const int invalid[] = {INT_MIN, -1, JIANGNAN+1, INT_MAX};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        s.scene = expected.scene = invalid[i];
        assert(!theater_apply(&s, "swipe", 1));
        assert(!theater_apply(&s, "swipe", -1));
        assert(!memcmp(&s, &expected, sizeof s));
    }
}

int main(void){
    check_swipes();
    theater s;
    theater_init(&s);
    for(int i=0;i<3;i++) assert(theater_apply(&s,"next",0));
    assert(s.scene==CABIN);
    assert(theater_apply(&s,"outside",0) && theater_apply(&s,"next",0) && s.scene==FIREWORKS);
    assert(theater_apply(&s,"home",0) && s.scene==CABIN);
    assert(theater_apply(&s,"fireworks",0) && scene_frames(s.scene)==90);
    assert(theater_apply(&s,"next",0) && s.scene==CABIN);
    assert(theater_apply(&s,"jiangnan",0) && s.scene==JIANGNAN);
    assert(scene_frames(s.scene)==240 && theater_apply(&s,"next",0) && s.scene==JIANGNAN);
    assert(theater_apply(&s,"home",0) && s.scene==CABIN);
    theater saved=s;
    assert(!theater_apply(&s,"brightness",14) && !theater_apply(&s,"home",1));
    assert(!theater_apply(&s,"volume",101) && !theater_apply(&s,"pattern",-1));
    assert(!theater_apply(&s,"__bad__",0) && !memcmp(&s,&saved,sizeof(s)));
    uint16_t m[28][16];
    for(int i=0;i<28;i++){
        assert(theater_apply(&s,"pattern",i) && s.pattern==i);
        theater_matrix(i,0,m[i]);
        for(int j=0;j<i;j++) assert(memcmp(m[i],m[j],sizeof(m[i])));
    }
    for(int j=0;j<4;j++){
        int16_t out[480]; int peak=0;
        int length=score_length(j);
        assert(length>24000);
        for(int i=0;i<length;i+=480){
            score_play(j,i,out,480);
            for(int k=0;k<480;k++) if(out[k]>peak) peak=out[k];
        }
        assert(peak>5000 && peak<29000);
    }
    puts("Scenes, validation, 28 motifs, 4 scores OK");
}
