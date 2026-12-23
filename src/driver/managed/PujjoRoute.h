/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include "../PujjoFirmwareCatalog.h"
#include "../PujjoIpc4Protocol.h"

enum pj_role { PJ_ARRAY, PJ_PHONES, PJ_HEADSET, PJ_SPEAKER, PJ_ROLES };
enum pj_edge { PJ_CREATE, PJ_SOURCE, PJ_LEVEL, PJ_SINK, PJ_BIND_IN, PJ_BIND_OUT,
               PJ_PAUSE, PJ_RUN, PJ_RESET, PJ_DELETE, PJ_GAIN };
/* One reserved graph per session. IDs are assigned by the controller owner
 * to avoid conflict with display audio and any other firmware clients. */
typedef struct {
    PJ_DWORD pipeline, host_tag, copier_a, copier_b, gain;
} pj_ids;
typedef struct {
    pj_firmware_profile copier, gain;
} pj_modules;
typedef struct {
    pj_ids ids;
    PJ_DWORD role, pages, copier, gain, source_bytes, sink_bytes;
    PJ_DWORD source[482], sink[44], level[16], volume[6];
} pj_route;
int pj_load_modules(const PJ_BYTE *ri, PJ_SIZE bytes, pj_modules *modules);
int pj_route_build(pj_route *r, const pj_modules *modules, const pj_ids *ids,
    PJ_DWORD role, const PJ_BYTE *gateway, PJ_DWORD bytes);
int pj_command(pj_route *r, enum pj_edge op, PJ_DWORD volume, pj_ipc4_packet *packet);
int pj_plan_pcm(PJ_DWORD role, PJ_DWORD request, PJ_DWORD *bytes, PJ_DWORD *frames);
/* CPU-only buffers, disjoint, little endian. One complete period. */
int pj_period(PJ_DWORD role, PJ_DWORD frames, PJ_BYTE *client, PJ_DWORD clientBytes,
              PJ_BYTE *wire, PJ_DWORD wireBytes);
int pj_geometry(PJ_DWORD role,const PJ_BYTE *blob,PJ_DWORD bytes);
