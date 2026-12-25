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


static const char *temp_path(const char *name) {
    static char path[512];
    const char *dir=getenv("TEMP"); if (!dir) dir=getenv("TMPDIR"); if (!dir) dir="/tmp";
    snprintf(path,sizeof(path),"%s/%s",dir,name);
    return path;
}
static size_t file_text(const char *path, char *text, size_t size) {
    FILE *f=fopen(path,"rb"); size_t n=f ? fread(text,1,size-1,f) : 0;
    if (f) fclose(f);
    text[n]=0;
    return n;
}
static PadSample sample_at(uint32_t ms, uint32_t buttons, int lx, int ly, int l2) {
    return (PadSample){ms,buttons,{(uint8_t)lx,(uint8_t)ly,128,128},(uint8_t)l2,0};
}

int main(void) {
    /* Step filter: the first sample is always written; a drift under REC_STEP is not; a step is. */
    const char *path=temp_path("owl-pad-record-test.txt");
    PadRecorder r={0};
    r.file=fopen(path,"w");
    CHECK(r.file);
    memset(&r.last,0xff,sizeof(r.last));
    PadSample s=sample_at(0,0,128,128,0);
    CHECK(padrec_add(&r,&s,1)==1);
    s=sample_at(10,0,129,127,1);                 /* sensor noise: nothing */
    CHECK(padrec_add(&r,&s,1)==0);
    s=sample_at(20,0,131,128,0);                 /* 3 steps: written */
    CHECK(padrec_add(&r,&s,1)==1);
    s=sample_at(30,BTN_CROSS,131,128,0);         /* a button: always */
    CHECK(padrec_add(&r,&s,1)==1);
    s=sample_at(40,BTN_CROSS,131,128,200);       /* L2 pressed */
    CHECK(padrec_add(&r,&s,1)==1);
    s=sample_at(50,BTN_CROSS,131,128,2);         /* L2 almost released: under the step but... */
    CHECK(padrec_add(&r,&s,1)==1);               /* ...200 -> 2 is a big step */
    s=sample_at(60,BTN_CROSS,131,128,0);         /* ...and the end is exact: written */
    CHECK(padrec_add(&r,&s,1)==1);
    s=sample_at(70,BTN_CROSS,131,128,0);
    CHECK(padrec_add(&r,&s,1)==0);               /* nothing new */
    s=sample_at(80,BTN_CROSS,132,128,0);         /* the manual recording (F9) keeps every change */
    CHECK(padrec_add(&r,&s,0)==1);

    /* The size limit stops it with a note. */
    r.bytes=REC_CAP;
    s=sample_at(90,0,200,128,0);
    CHECK(padrec_add(&r,&s,1)==0 && r.file==NULL && r.full==1);
    char text[4096];
    file_text(path,text,sizeof(text));
    CHECK(strstr(text,"# stopped: size limit"));

    /* Playing it back: "#" lines are skipped, the numbers come back. */
    PadSample *list=NULL;
    size_t count=load_pad_recording(path,&list);
    CHECK(count==7 && list);
    CHECK(list[0].ms==0 && list[0].axes[0]==128);
    CHECK(list[2].buttons==BTN_CROSS && list[3].l2==200 && list[6].axes[0]==132);
    free(list);
    CHECK(load_pad_recording("/nonexistent/owl.txt",&list)==0 && list==NULL);
    CHECK(load_pad_recording(NULL,&list)==0);

    /* GOW3_PAD_RECORD_AUTO: the first sample opens the file, with a header and nothing but numbers. */
    const char *auto_path=temp_path("owl-pad-record-auto.txt");
    remove(auto_path);
    setenv("GOW3_PAD_RECORD_AUTO",auto_path,1);
    PadData d; memset(&d,0,sizeof(d));
    d.left_x=d.left_y=d.right_x=d.right_y=128;
    record_auto(&d);
    SDL_Delay(30);                                /* a later time stamp for the next line */
    d.buttons=BTN_TRIANGLE; d.left_x=250;
    record_auto(&d);
    d.timestamp=12345; /* nothing but the input is read */
    record_auto(&d);
    CHECK(auto_rec.file);
    fclose(auto_rec.file); auto_rec.file=NULL;
    file_text(auto_path,text,sizeof(text));
    CHECK(!strncmp(text,"# OWL pad recording",19));
    int lines=0;
    for (char *p=strtok(text,"\n");p;p=strtok(NULL,"\n")) {
        if (*p=='#') continue;
        ++lines;
        for (const char *c=p;*c;++c) CHECK((*c>='0' && *c<='9') || *c==' ' || *c=='\r');
    }
    CHECK(lines==2);
    /* GOW3_PAD_REPLAY: the recording just written plays back in time and ends by itself. */
    setenv("GOW3_PAD_REPLAY",auto_path,1);
    replay_armed=1; replay_start=0;
    PadData played; memset(&played,0,sizeof(played));
    replay_sample(&played);                       /* time 0: the first line (all buttons "pressed" by the 0xff marker) */
    CHECK(replay_count==2 && played.left_x==128);
    SDL_Delay(60);
    replay_sample(&played);                       /* the last line: triangle, stick at 250 */
    CHECK(played.buttons==BTN_TRIANGLE && played.left_x==250);
    SDL_Delay(600);
    played.buttons=0;
    replay_sample(&played);                       /* over: the player's own input again */
    CHECK(replay_armed==2 && played.buttons==0);
    remove(path); remove(auto_path);
    puts("PASS: pad input recording");
    return 0;
}
