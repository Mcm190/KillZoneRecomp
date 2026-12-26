#define _GNU_SOURCE
#include "../src/runtime_pad.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define setenv(name, value, overwrite) _putenv_s(name, value)
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

int gow3gpu_overlay_captures_input(void) { return 0; }
int gow3gpu_vibration_percent(void) { return 100; }
void gow3gpu_mouse_configure(int look) { (void)look; }
void gow3gpu_input_settings(Gow3InputSettings *out) { memset(out,0,sizeof(*out)); }
int gow3gpu_mouse_sample(float *dx, float *dy, uint32_t *buttons, int *wheel) {
    (void)dx; (void)dy; (void)buttons; (void)wheel;
    return 0;
}
int gow3gpu_adaptive_triggers(void) { return 0; }
void gow3gpu_quick_menu_open(void) {}
void gow3gpu_button_maps(char *keys, uint64_t keys_size, char *pad, uint64_t pad_size) {
    (void)keys_size; (void)pad_size;
    keys[0]=pad[0]=0;
}
uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name;
    return 0;
}



static size_t read_all(FILE *f, char *text, size_t size) {
    fflush(f);
    rewind(f);
    size_t n=fread(text,1,size-1,f);
    text[n]=0;
    return n;
}

int main(void) {
    SDL_setenv_unsafe("SDL_VIDEODRIVER","dummy",1);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    CHECK(runtime_pad_learn_start());

    /* A DirectInput-style pad nobody wrote a mapping for: an arcade stick, 6 axes, 12 buttons, 1 hat. */
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_ARCADE_STICK;
    desc.naxes=6; desc.nbuttons=12; desc.nhats=1;
    desc.name="Generic \"USB\" Pad";
    desc.vendor_id=0x0079; desc.product_id=0x0006;
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);
    CHECK(id!=0);
    CHECK(!SDL_IsGamepad(id));
    SDL_Joystick *mine=SDL_OpenJoystick(id);
    CHECK(mine);
    CHECK(SDL_SetJoystickVirtualAxis(mine,4,-32768));      /* a trigger that rests at -1 */

    FILE *out=tmpfile();
    CHECK(out);
    char text[4096];
    CHECK(runtime_pad_learn_step(out,200)>=1);
    read_all(out,text,sizeof(text));
    CHECK(strstr(text,"\"event\":\"pad\""));
    CHECK(strstr(text,"\"name\":\"Generic \\\"USB\\\" Pad\""));      /* the quote is escaped */
    CHECK(strstr(text,"\"vid\":121,\"pid\":6,\"axes\":6,\"buttons\":12,\"hats\":1,\"mapped\":false}"));

    /* A button, a hat, a stick and the trigger. */
    fclose(out); out=tmpfile();
    CHECK(SDL_SetJoystickVirtualButton(mine,3,true));
    CHECK(runtime_pad_learn_step(out,200)==1);
    CHECK(SDL_SetJoystickVirtualButton(mine,3,false));
    CHECK(SDL_SetJoystickVirtualHat(mine,0,SDL_HAT_UP));
    CHECK(runtime_pad_learn_step(out,200)>=1);
    CHECK(SDL_SetJoystickVirtualHat(mine,0,SDL_HAT_CENTERED));
    runtime_pad_learn_step(out,50);                         /* centred: nothing written */
    CHECK(SDL_SetJoystickVirtualAxis(mine,1,3000));         /* jitter: nothing */
    runtime_pad_learn_step(out,50);
    CHECK(SDL_SetJoystickVirtualAxis(mine,1,-32768));       /* stick up */
    CHECK(runtime_pad_learn_step(out,200)>=1);
    CHECK(SDL_SetJoystickVirtualAxis(mine,4,32767));        /* trigger pulled from -1 to +1 */
    CHECK(runtime_pad_learn_step(out,200)>=1);
    read_all(out,text,sizeof(text));
    CHECK(strstr(text,"{\"event\":\"button\",\"id\":"));
    CHECK(strstr(text,"\"index\":3}"));
    CHECK(strstr(text,"\"event\":\"hat\"") && strstr(text,"\"index\":0,\"value\":1}"));
    CHECK(strstr(text,"\"event\":\"axis\"") && strstr(text,"\"index\":1,\"value\":-1.000,\"rest\":0.000}"));
    CHECK(strstr(text,"\"index\":4,\"value\":1.000,\"rest\":-1.000}"));
    CHECK(!strstr(text,"3000"));
    /* Exactly one line each: button, hat, two axes. */
    int lines=0;
    for (const char *c=text;*c;++c) lines+=*c=='\n';
    CHECK(lines==4);

    /* It is named in the game's log once (not captured here: it must not crash or repeat). */
    report_unmapped();
    report_unmapped();

    /* Unplugged. */
    fclose(out); out=tmpfile();
    SDL_CloseJoystick(mine);
    CHECK(SDL_DetachVirtualJoystick(id));
    runtime_pad_learn_step(out,200);
    read_all(out,text,sizeof(text));
    CHECK(strstr(text,"\"event\":\"gone\""));
    fclose(out);
    runtime_pad_learn_stop();
    puts("PASS: controller setup (learn mode)");
    return 0;
}
