/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include "PujjoStageInterface.h"
#include "PujjoIpc4Protocol.h"

/* In-driver binding only. The parent owns both BARs, DMA, the powered
 * device and the exclusive transaction for the lifetime of these calls. */
typedef struct _PJ_LOADER_IO {
    PVOID Context;
    NTSTATUS (*Transfer)(PVOID);
    NTSTATUS (*Detach)(PVOID);
    NTSTATUS (*ReceiveReady)(PVOID);
    NTSTATUS (*Query)(PVOID, const pj_ipc4_packet *, PUCHAR, ULONG *);
    NTSTATUS (*Shutdown)(PVOID);
} PJ_LOADER_IO;

#ifdef __cplusplus
extern "C" {
#endif
NTSTATUS PjValidateImage(PUCHAR, ULONG, ULONG *, ULONG *, USHORT *);
VOID PjRunParentLoader(const PJ_LOADER_IO *, const USHORT *, PUCHAR, PJ_BOOT_RESULT *);
#ifdef __cplusplus
}
#endif
