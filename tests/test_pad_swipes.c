/* Touchpad swipes on pads without a touchpad (src/runtime_pad.c swipe_chord, play_swipe): fake
 * pad states, and a scripted pad file (GOW3_PAD_FILE) through sample(). */
#define _GNU_SOURCE
#include "../src/runtime_pad.c"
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
    CHECK(s.touch_count==1 && s.touches[0].x>=960-450 && s.touches[0].x<960 && (s.buttons & BTN_R1) && !(s.buttons & BTN_RIGHT));
    CHECK(s.touches[0].id!=first_id); /* a new swipe is a new finger */
    usleep(SWIPE_US);
    /* Off: the D-pad reaches the game as before and nothing swipes. */
    usleep(300000);
    test_swipes_mode=0;
    f=fopen(path,"w"); CHECK(f); fputs("l1 down\n",f); fclose(f);
    usleep(1100000);
    sample(&s);
    CHECK(s.touch_count==0 && (s.buttons & BTN_DOWN) && (s.buttons & BTN_L1));
    remove(path);
    puts("PASS: touchpad swipes without a touchpad");
    return 0;
}
