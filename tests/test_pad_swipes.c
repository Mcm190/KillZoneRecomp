/* Touchpad swipes on pads without a touchpad (src/runtime_pad.c swipe_chord, play_swipe): fake
 * pad states, and a scripted pad file (GOW3_PAD_FILE) through sample(). */
#define _GNU_SOURCE
#include "../src/runtime_pad.c"
#include "../src/swipe_trace.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

static int test_swipes_mode=1;
int gow3gpu_overlay_captures_input(void) { return 0; }
int gow3gpu_vibration_percent(void) { return 100; }
void gow3gpu_mouse_configure(int look) { (void)look; }
void gow3gpu_input_settings(Gow3InputSettings *out) { memset(out,0,sizeof(*out)); out->pad_swipes=test_swipes_mode; }
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel) {
    (void)dx; (void)dy; (void)buttons; (void)wheel;
    return 0;
}
int gow3gpu_adaptive_triggers(void) { return 0; }
void gow3gpu_quick_menu_open(void) {}
int gow3gpu_owl_back_tap(void) { return 0; }
void runtime_ds5_update(void *gamepad, int level, uint64_t now_us) { (void)gamepad; (void)level; (void)now_us; }
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size) {
    (void)keys_size; (void)pad_size;
    keys[0]=pad[0]=0;
}
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}

static PadData state(uint32_t buttons) { PadData d; memset(&d,0,sizeof(d)); d.buttons=buttons; return d; }

/* Model of what the game does with the touchpad (read from the recompiled code, see
 * research\SWIPES-NOTES.md): one finger position per frame (the mean of the frame's samples) and
 * the swipe detector at guest 0x8ece50. Thresholds and history sizes are resource values the code
 * does not show (defaults 2, 2, 0, 0), so the test tries a range. */
typedef struct { int n, was_down; float hx[8], hy[8], t, vx, vy; } Detector;
static void detector_frame(Detector *m, int down, float x, float y, float dt, int max_hist, int req_hist, float thx, float thy) {
    if (!down) { memset(m,0,sizeof(*m)); return; }
    memmove(m->hx+1,m->hx,7*sizeof(float)); memmove(m->hy+1,m->hy,7*sizeof(float));
    m->hx[0]=x; m->hy[0]=y;
    if (m->n<max_hist) ++m->n;
    if (!m->was_down) { m->t=0; m->vx=m->vy=0; }
    else {
        m->t+=dt;
        const float dx=x-m->hx[m->n-1], dy=y-m->hy[m->n-1];
        if (m->n>=req_hist && (fabsf(dx)>thx || fabsf(dy)>thy)) { m->vx=dx/m->t; m->vy=dy/m->t; }
        else m->vx=m->vy=0;
    }
    m->was_down=1;
}
/* Frames of a swipe at fps (first frame phase_us after the press); returns the frames that had a
 * velocity in the swipe's direction and none anywhere else. */
static int swipe_frames_detected(const SwipeShape *s, int dir, int fps, int phase_us, float thx, float thy, int max_hist, int *wrong) {
    Detector m; memset(&m,0,sizeof(m));
    int hits=0; *wrong=0;
    const uint64_t frame=1000000/fps;
    for (uint64_t t=phase_us; t<s->rest+s->move+s->tail+3*frame; t+=frame) {
        uint16_t x=0,y=0;
        const int down=swipe_finger(s,dir,t,&x,&y);
        detector_frame(&m,down,x,y,(float)frame/1e6f,max_hist,2,thx,thy);
        const float along=dir<2 ? m.vy*(dir==0 ? -1 : 1) : m.vx*(dir==2 ? -1 : 1);
        const float across=dir<2 ? m.vx : m.vy;
        if (along>0 && across==0) ++hits;
        else if (along!=0 || across!=0) ++*wrong;
        if (!down && (m.vx!=0 || m.vy!=0)) ++*wrong; /* the frame the finger lifts: nothing left */
    }
    return hits;
}

int main(void) {
    /* GOW3_TEST_PAD=xbox360: the virtual Xbox 360 pad of the in-game check is a gamepad without a
     * touchpad, so the chord path is the one of a real Xbox pad. Real Sony pads are hidden here. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES,"0x054c/0x0ce6,0x054c/0x0df2,0x054c/0x05c4,0x054c/0x09cc");
    _putenv_s("GOW3_TEST_PAD","xbox360");
    {
        SDL_Gamepad *g=current_gamepad();
        CHECK(g);
        CHECK(SDL_GetGamepadType(g)==SDL_GAMEPAD_TYPE_XBOX360);
        CHECK(SDL_GetNumGamepadTouchpads(g)==0);
        PadData v;
        sample_host(&v);
        CHECK(!swipe_pad_touchpad && v.buttons==0);
    }
    /* Chord: L1 + each D-pad direction is one swipe; L1 stays, the D-pad is hidden. */
    const uint32_t dirs[4][2]={{BTN_UP,SWIPE_UP},{BTN_DOWN,SWIPE_DOWN},{BTN_LEFT,SWIPE_LEFT},{BTN_RIGHT,SWIPE_RIGHT}};
    for (int i=0;i<4;++i) {
        PadData d=state(BTN_L1|BTN_CROSS|dirs[i][0]);
        CHECK(swipe_chord(&d,1,0,0)==1);
        CHECK(d.buttons==(BTN_L1|BTN_CROSS|dirs[i][1]));
    }
    /* D-pad alone, modifier alone: untouched. */
    PadData d=state(BTN_UP);
    CHECK(swipe_chord(&d,1,0,0)==0 && d.buttons==BTN_UP);
    d=state(BTN_L1);
    CHECK(swipe_chord(&d,1,0,0)==0 && d.buttons==BTN_L1);
    /* Other modifiers: R1 and L3 chords, and L1 does not count then. */
    d=state(BTN_R1|BTN_LEFT); CHECK(swipe_chord(&d,2,0,0)==1 && d.buttons==(BTN_R1|SWIPE_LEFT));
    d=state(BTN_L3|BTN_DOWN); CHECK(swipe_chord(&d,3,0,0)==1 && d.buttons==(BTN_L3|SWIPE_DOWN));
    d=state(BTN_L1|BTN_UP); CHECK(swipe_chord(&d,2,0,0)==0 && d.buttons==(BTN_L1|BTN_UP));
    /* Off, a pad with a touchpad (DualShock/DualSense), the player's own swipe bindings: never. */
    d=state(BTN_L1|BTN_UP); CHECK(swipe_chord(&d,0,0,0)==0 && d.buttons==(BTN_L1|BTN_UP));
    d=state(BTN_L1|BTN_UP); CHECK(swipe_chord(&d,1,1,0)==0 && d.buttons==(BTN_L1|BTN_UP));
    d=state(BTN_L1|BTN_UP); CHECK(swipe_chord(&d,1,0,1)==0 && d.buttons==(BTN_L1|BTN_UP));
    d=state(BTN_L1|BTN_UP); CHECK(swipe_chord(&d,7,0,0)==0 && d.buttons==(BTN_L1|BTN_UP));
    /* Two directions at once: one swipe, up wins; all D-pad bits hidden. */
    d=state(BTN_L1|BTN_UP|BTN_LEFT); CHECK(swipe_chord(&d,1,0,0)==1 && d.buttons==(BTN_L1|SWIPE_UP));
    /* The maps: no default swipe source; a bound one is detected. */
    CHECK(!maps_have_swipes());
    ButtonMap saved=pad_map;
    CHECK(apply_button_map(&pad_map,"swipe_up=misc1",false)==1 && maps_have_swipes());
    pad_map=saved;
    CHECK(!maps_have_swipes());

    /* A scripted pad file through sample(): "l1 up" plays one swipe up, the L1 button stays. */
    char path[256];
    snprintf(path,sizeof(path),"swipes_test_%d.txt",(int)getpid());
    _putenv_s("GOW3_PAD_FILE",path);
    FILE *f=fopen(path,"w"); CHECK(f); fputs("l1 up\n",f); fclose(f);
    PadData s;
    sample(&s);
    CHECK(s.buttons & BTN_L1);
    CHECK(!(s.buttons & BTN_UP));
    CHECK(s.touch_count==1);
    CHECK(s.touches[0].y>600 && s.touches[0].x>=950 && s.touches[0].x<=970); /* starts low, through the centre */
    const uint16_t first_y=s.touches[0].y;
    const uint8_t first_id=s.touches[0].id;
    usleep(200000); /* past the rest where it lands; Windows sleeps coarsely: judge only while it slides */
    sample(&s);
    if (s.timestamp-swipe.start<SWIPE_REST_US+SWIPE_MOVE_US)
        CHECK(s.touch_count==1 && s.touches[0].y<first_y && s.touches[0].id==first_id); /* moving up, same finger */
    usleep(SWIPE_US+50000);
    sample(&s); /* swipe over; held keys do not repeat it */
    CHECK(s.touch_count==0 && (s.buttons & BTN_L1) && !(s.buttons & BTN_UP));
    /* Released and pressed again: a new swipe, now a swipe right with R1 chosen. */
    f=fopen(path,"w"); CHECK(f); fputs("\n",f); fclose(f);
    usleep(1100000); /* the file's mtime has whole seconds on Windows; the size tells, but be safe */
    sample(&s);
    CHECK(s.touch_count==0);
    test_swipes_mode=2;
    f=fopen(path,"w"); CHECK(f); fputs("r1 right\n",f); fclose(f);
    usleep(30000);
    sample(&s);
    CHECK(s.touch_count==1 && s.touches[0].x>=100 && s.touches[0].x<960 && (s.buttons & BTN_R1) && !(s.buttons & BTN_RIGHT));
    CHECK(s.touches[0].id!=first_id); /* a new swipe is a new finger */
    usleep(SWIPE_US);
    /* Off: the D-pad reaches the game as before and nothing swipes. */
    usleep(300000);
    test_swipes_mode=0;
    f=fopen(path,"w"); CHECK(f); fputs("l1 down\n",f); fclose(f);
    usleep(1100000);
    sample(&s);
    CHECK(s.touch_count==0 && (s.buttons & BTN_DOWN) && (s.buttons & BTN_L1));
    /* The generated frames through the model of the game's detector: every direction, 30/60/144
     * fps, any frame phase, thresholds from 0 to a real flick's size (scaled down at 144 fps): the flick is read as a swipe
     * in its own direction on several frames and never as another direction. The old slow swipe is
     * only here to show what the change fixes (it steps ~50 px a frame, under a 120 px threshold). */
    for (int dir=0; dir<4; ++dir)
        for (int fps=30; fps<=144; fps= fps==30 ? 60 : fps==60 ? 144 : 999)
            for (int phase=0; phase<(int)(1000000/fps); phase+=3700) {
                int wrong;
                const float thx[3]={0,100,200}, thy[3]={0,60,110};
                const float scale=fps>60 ? 60.0f/fps : 1.0f; /* a flick steps less per frame at 144 fps */
                for (int k=0;k<3;++k) {
                    const int hits=swipe_frames_detected(&swipe_flick,dir,fps,phase,thx[k]*scale,thy[k]*scale,2,&wrong);
                    CHECK(wrong==0);
                    CHECK(hits>=(fps==30 ? 1 : 2));
                }
            }
    {
        int wrong;
        CHECK(swipe_frames_detected(&swipe_old,3,60,0,120,60,2,&wrong)==0); /* 900/18 = 50 px a frame */
        CHECK(swipe_frames_detected(&swipe_flick,3,60,0,120,60,2,&wrong)>=3);
        /* A flick has a finger in 5 or more frames at 60 fps, 3 or more at 30: enough for a history of 2..4 */
        CHECK(swipe_frames_detected(&swipe_flick,0,60,0,0,0,4,&wrong)>=3 && wrong==0);
        /* The finger lifts while moving, inside the pad, and never touches the pad's edge */
        uint16_t x,y;
        CHECK(swipe_finger(&swipe_flick,2,SWIPE_US-1,&x,&y) && x>=100 && x<400 && y>=469 && y<=473);
        CHECK(swipe_finger(&swipe_flick,0,SWIPE_US-1,&x,&y) && y>=40 && y<120);
        CHECK(swipe_finger(&swipe_flick,3,0,&x,&y) && x>=100 && x<=200); /* touches down at the near end */
        CHECK(!swipe_finger(&swipe_flick,3,SWIPE_US,&x,&y));
        CHECK(swipe_finger(&swipe_flick,1,SWIPE_US-1,&x,&y) && y<=942 && x>=955 && x<=965);
    }
    {   /* Swipe trace helpers (src/swipe_trace.h, GOW3_SWIPE_TRACE diagnostic) */
        Gow3SwipeFrame f={0};
        CHECK(!gow3_swipe_frame_interesting(&f));
        f.was_touching=1; CHECK(gow3_swipe_frame_interesting(&f));
        f.was_touching=0; f.vy=-3.0f; CHECK(gow3_swipe_frame_interesting(&f));
        uint64_t seen[2]; unsigned n=0;
        CHECK(gow3_swipe_note_reader(seen,&n,2,0x10) && !gow3_swipe_note_reader(seen,&n,2,0x10));
        CHECK(gow3_swipe_note_reader(seen,&n,2,0x20) && !gow3_swipe_note_reader(seen,&n,2,0x30) && n==2);
    }
    remove(path);
    puts("PASS: touchpad swipes without a touchpad");
    return 0;
}
