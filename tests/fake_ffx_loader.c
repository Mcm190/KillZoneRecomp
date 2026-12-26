/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: a stand-in amd_fidelityfx_loader_vk.dll for tests/test_ffx_sdk_loader.cpp. No AMD code: it
 * only exports the five ffx API names and answers the version query. FAKE_FFX_full: FSR 3.1.6 and
 * 4.1.2 offered. FAKE_FFX_old: only 3.1.6 (a card or driver without FSR 4). FAKE_FFX_noexport: no
 * ffxDispatch. FAKE_FFX_noquery: the version query fails. */
#include <stdint.h>
#include <string.h>

#define EXPORT __declspec(dllexport)

typedef struct header { uint64_t type; struct header* next; } header_t;
typedef struct {
    header_t header;
    uint64_t create_desc_type;
    void* device;
    uint64_t* output_count;
    uint64_t* version_ids;
    const char** version_names;
} get_versions_t;

#define GET_VERSIONS 4u
#define RETURN_OK 0u
#define RETURN_ERROR 1u
#define RETURN_NO_PROVIDER 4u

EXPORT uint32_t ffxCreateContext(void** context, header_t* desc, const void* callbacks) {
    (void)desc; (void)callbacks;
    *context = 0;
    return RETURN_NO_PROVIDER; /* no GPU work in tests */
}
EXPORT uint32_t ffxDestroyContext(void** context, const void* callbacks) { (void)context; (void)callbacks; return RETURN_OK; }
EXPORT uint32_t ffxConfigure(void** context, const header_t* desc) { (void)context; (void)desc; return RETURN_OK; }
EXPORT uint32_t ffxQuery(void** context, header_t* desc) {
    (void)context;
#ifdef FAKE_FFX_noquery
    (void)desc;
    return RETURN_ERROR;
#else
#ifdef FAKE_FFX_old
    static const uint64_t ids[] = {0x316};
    static const char* names[] = {"3.1.6"};
#else
    static const uint64_t ids[] = {0x316, 0x412};
    static const char* names[] = {"3.1.6", "4.1.2"};
#endif
    const uint64_t n = sizeof(ids) / sizeof(ids[0]);
    if (desc->type != GET_VERSIONS) {
        return RETURN_ERROR;
    }
    get_versions_t* q = (get_versions_t*)desc;
    if (!q->device || !q->output_count) {
        return RETURN_ERROR;
    }
    if (q->version_ids || q->version_names) {
        const uint64_t count = *q->output_count < n ? *q->output_count : n;
        for (uint64_t i = 0; i < count; ++i) {
            if (q->version_ids) q->version_ids[i] = ids[i];
            if (q->version_names) q->version_names[i] = names[i];
        }
        *q->output_count = count;
    } else {
        *q->output_count = n;
    }
    return RETURN_OK;
#endif
}
#ifndef FAKE_FFX_noexport
EXPORT uint32_t ffxDispatch(void** context, const header_t* desc) { (void)context; (void)desc; return RETURN_ERROR; }
#endif
