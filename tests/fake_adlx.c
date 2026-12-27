// A stand-in for the Radeon driver's amdadlx64.dll, for tests/test_amd_vrr.py only. It is NOT AMD code:
// it only has tables of the same shape as the public ADLX interface (the slot order of the SDK's C
// tables), so the launcher's helper (launcher/kzsf_amdvrr.py) can be run without a Radeon. Every slot
// the helper must not touch writes "FORBIDDEN ..." into the file named by FAKE_ADLX_LOG; the allowed
// ones write their name.
//
// FAKE_ADLX chooses the behaviour: a list of displays as two digits each, "supported enabled", joined
// by commas ("11" one display with FreeSync on; "10,10" two with it off; "" none); "hang" never
// answers; "crash" faults; "abort" ends the process on the spot; "fail" makes ADLXInitialize fail;
// "nofs" gives no FreeSync object.
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int Result;
typedef struct Object {
    const void* const* table;
    int index;
} Object;

static void Note(const char* text) {
    const char* path = getenv("FAKE_ADLX_LOG");
    if (!path) {
        return;
    }
    FILE* file = fopen(path, "a");
    if (file) {
        fprintf(file, "%s\n", text);
        fclose(file);
    }
}

static const char* Mode(void) {
    const char* mode = getenv("FAKE_ADLX");
    return mode ? mode : "";
}

static int DisplayCount(void) {
    const char* mode = Mode();
    if (!*mode || (*mode != '0' && *mode != '1')) {
        return 0;
    }
    int count = 1;
    for (const char* p = mode; *p; ++p) {
        count += *p == ',';
    }
    return count;
}

static int DisplayFlag(int index, int which) { // which: 0 supported, 1 enabled
    const char* p = Mode();
    for (int i = 0; i < index && p; ++i) {
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
    return p && strlen(p) > (size_t)which && p[which] == '1';
}

#define BAD(name, slot)                                                                            \
    static Result name##_slot##slot(void* self) {                                                  \
        (void)self;                                                                                \
        Note("FORBIDDEN " #name " slot " #slot);                                                   \
        return 3;                                                                                  \
    }

// IADLXDisplayFreeSync: 0 Acquire, 1 Release, 2 QueryInterface, 3 IsSupported, 4 IsEnabled, 5 SetEnabled.
BAD(freesync, 0) BAD(freesync, 1) BAD(freesync, 2)
static Result FreeSyncIsSupported(Object* self, unsigned char* out) {
    Note("IsSupported");
    *out = (unsigned char)DisplayFlag(self->index, 0);
    return 0;
}
static Result FreeSyncIsEnabled(Object* self, unsigned char* out) {
    Note("IsEnabled");
    *out = (unsigned char)DisplayFlag(self->index, 1);
    return 0;
}
static Result FreeSyncSetEnabled(Object* self, unsigned char enabled) {
    (void)self;
    (void)enabled;
    Note("FORBIDDEN SetEnabled");
    return 0;
}
static const void* const freesync_table[] = {freesync_slot0, freesync_slot1, freesync_slot2,
                                             FreeSyncIsSupported, FreeSyncIsEnabled, FreeSyncSetEnabled};

// IADLXDisplay: 14 slots, none of them for the helper.
BAD(display, 0) BAD(display, 1) BAD(display, 2) BAD(display, 3) BAD(display, 4) BAD(display, 5) BAD(display, 6)
BAD(display, 7) BAD(display, 8) BAD(display, 9) BAD(display, 10) BAD(display, 11) BAD(display, 12) BAD(display, 13)
static const void* const display_table[] = {display_slot0, display_slot1, display_slot2,  display_slot3,
                                            display_slot4, display_slot5, display_slot6,  display_slot7,
                                            display_slot8, display_slot9, display_slot10, display_slot11,
                                            display_slot12, display_slot13};

static Object displays[16];
static Object freesyncs[16];

// IADLXDisplayList: 0-2 IADLXInterface, 3 Size, 4 Empty, 5 Begin, 6 End, 7 At, 8 Clear, 9 Remove_Back,
// 10 Add_Back, 11 At (display), 12 Add_Back (display).
BAD(list, 0) BAD(list, 1) BAD(list, 2) BAD(list, 4) BAD(list, 5) BAD(list, 6) BAD(list, 7) BAD(list, 8)
BAD(list, 9) BAD(list, 10) BAD(list, 12)
static unsigned ListSize(Object* self) {
    (void)self;
    Note("Size");
    return (unsigned)DisplayCount();
}
static Result ListAtDisplay(Object* self, unsigned index, Object** out) {
    (void)self;
    Note("At");
    if (index >= (unsigned)DisplayCount() || index >= 16) {
        return 4;
    }
    displays[index].table = display_table;
    displays[index].index = (int)index;
    *out = &displays[index];
    return 0;
}
static const void* const list_table[] = {list_slot0, list_slot1, list_slot2, ListSize,    list_slot4,
                                         list_slot5, list_slot6, list_slot7, list_slot8,  list_slot9,
                                         list_slot10, ListAtDisplay, list_slot12};
static Object list = {list_table, 0};

// IADLXDisplayServices: 0-2 IADLXInterface, 3 GetNumberOfDisplays, 4 GetDisplays, 5-8, 9 GetFreeSync, 10-19.
BAD(services, 0) BAD(services, 1) BAD(services, 2) BAD(services, 3) BAD(services, 5) BAD(services, 6)
BAD(services, 7) BAD(services, 8) BAD(services, 10) BAD(services, 11) BAD(services, 12) BAD(services, 13)
BAD(services, 14) BAD(services, 15) BAD(services, 16) BAD(services, 17) BAD(services, 18) BAD(services, 19)
static Result ServicesGetDisplays(Object* self, Object** out) {
    (void)self;
    Note("GetDisplays");
    *out = &list;
    return 0;
}
static Result ServicesGetFreeSync(Object* self, Object* display, Object** out) {
    (void)self;
    Note("GetFreeSync");
    if (getenv("FAKE_ADLX_NOFS") || display < displays || display >= displays + 16) {
        return 12; // ADLX_NOT_SUPPORTED
    }
    const int index = (int)(display - displays);
    freesyncs[index].table = freesync_table;
    freesyncs[index].index = index;
    *out = &freesyncs[index];
    return 0;
}
static const void* const services_table[] = {
    services_slot0,  services_slot1,  services_slot2,  services_slot3,  ServicesGetDisplays,
    services_slot5,  services_slot6,  services_slot7,  services_slot8,  ServicesGetFreeSync,
    services_slot10, services_slot11, services_slot12, services_slot13, services_slot14,
    services_slot15, services_slot16, services_slot17, services_slot18, services_slot19};
static Object services = {services_table, 0};

// IADLXSystem: 0 HybridGraphicsType, 1 GetGPUs, 2 QueryInterface, 3 GetDisplaysServices, 4-11.
BAD(system, 0) BAD(system, 1) BAD(system, 2) BAD(system, 4) BAD(system, 5) BAD(system, 6) BAD(system, 7)
BAD(system, 8) BAD(system, 9) BAD(system, 10) BAD(system, 11)
static Result SystemGetDisplaysServices(Object* self, Object** out) {
    (void)self;
    Note("GetDisplaysServices");
    *out = &services;
    return 0;
}
static const void* const system_table[] = {system_slot0, system_slot1, system_slot2, SystemGetDisplaysServices,
                                           system_slot4, system_slot5, system_slot6, system_slot7,
                                           system_slot8, system_slot9, system_slot10, system_slot11};
static Object the_system = {system_table, 0};

__declspec(dllexport) Result ADLXInitialize(unsigned long long version, Object** out) {
    char text[64];
    snprintf(text, sizeof(text), "ADLXInitialize %llx", version);
    Note(text);
    const char* mode = Mode();
    if (!strcmp(mode, "hang")) {
        Sleep(120000);
    }
    if (!strcmp(mode, "crash")) {
        *(volatile int*)0 = 1;
    }
    if (!strcmp(mode, "abort")) {
        TerminateProcess(GetCurrentProcess(), 0xC0000374u); // as a heap-corruption stop ends a process
    }
    if (!strcmp(mode, "fail")) {
        return 3;
    }
    if (!strcmp(mode, "nofs")) {
        _putenv_s("FAKE_ADLX", "11");
        _putenv_s("FAKE_ADLX_NOFS", "1");
    }
    *out = &the_system;
    return 0;
}

__declspec(dllexport) Result ADLXTerminate(void) {
    Note("FORBIDDEN ADLXTerminate");
    return 0;
}
