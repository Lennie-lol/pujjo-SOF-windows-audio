/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
/* Include ntddk.h before this header. Version 2 has no publish/start
 * operation. Release is synchronous unsubscribe plus mapping teardown.
 * The ISR may not queue work that outlives a DPC flush or re-enter the API.
 * The consumer must Release before dereferencing the interface. */
typedef int (*PJ_ISR)(PVOID);

/* ADSP PDO only. All methods are PASSIVE_LEVEL. Stage copies a complete
 * image and atomically leases the first capture and first playback streams.
 * The caller owns no mapping, CPU address, stream pointer or BAR. */
DEFINE_GUID(GUID_PUJJO_PRIVATE_STAGE,
    0x9b2b0208,0x0ae7,0x46bd,0x98,0xb4,0x3e,0x83,0x05,0xb1,0x49,0x23);

typedef struct _PJ_TOKEN {
    UINT64 Epoch;       // unique per prepared PCI FDO across the driver
    UINT64 Generation;  // one immutable mapping set per lease
} PJ_TOKEN;

typedef struct _PJ_STAGE_INTERFACE {
    INTERFACE Header;
    NTSTATUS (*Stage)(PVOID, const UCHAR *, ULONG, PJ_TOKEN *);
    NTSTATUS (*Subscribe)(PVOID, PJ_TOKEN, PJ_ISR, PVOID);
    NTSTATUS (*Release)(PVOID, PJ_TOKEN);
} PJ_STAGE_INTERFACE;
