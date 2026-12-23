/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include "../PujjoFixedTypes.h"

#define PJ3_IMAGE 525056u
#define PJ3_PREFIX 768u
#define PJ3_READY 108u
#define PJ3_UP 0x81000u
#define PJ3_DOWN 0xa0000u
#define PJ3_STREAM 0xc1000u
#define PJ3_PARAMS 0x60010000u
#define PJ3_FREE 0x60030000u
#define PJ3_START 0x60040000u
#define PJ3_STOP 0x60050000u

int pj3_image(const PJ_BYTE *ri, PJ_DWORD bytes);
int pj3_ready(const PJ_BYTE *data, PJ_DWORD bytes);
typedef struct { PJ_DWORD word[27]; } pj3_request;
int pj3_encode(pj3_request *q, PJ_DWORD command, PJ_DWORD component, PJ_DWORD tag);
int pj3_reply(const pj3_request *q, const PJ_BYTE *data, PJ_DWORD bytes);

/* Linux v6.12 sof_ipc_dai_config, including the full platform union. */
typedef struct { PJ_DWORD word[54]; } pj3_dai;
void pj3_ssp0(pj3_dai *config);
