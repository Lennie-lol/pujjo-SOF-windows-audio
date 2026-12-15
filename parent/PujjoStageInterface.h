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

/* V3 is a separate, one-shot, synchronous ADSP interface. The input is a
 * resident, complete RI. No exported raw register, address or start method.
 * A version result is evidence of an exchange only. Check the return value
 * and both cleanup statuses before treating the operation as successful. */
DEFINE_GUID(GUID_PUJJO_PRIVATE_BOOT,
    0x996c8fd0,0x71fd,0x4481,0x8b,0x07,0xf2,0x7d,0xaf,0xb8,0x78,0xb1);

typedef struct _PJ_BOOT_RESULT {
    PJ_TOKEN Token;
    NTSTATUS ExchangeStatus, ShutdownStatus, RetirementStatus;
    ULONG PublishedMask, DetachedMask; /* SD index bits, never DMA addresses */
    ULONG RomStatus;
    ULONG ReadyAcknowledged, VersionAcknowledged;
    USHORT Version[4];
} PJ_BOOT_RESULT;

typedef struct _PJ_BOOT_INTERFACE {
    INTERFACE Header;
    NTSTATUS (*LoadFirmware)(PVOID, const UCHAR *, ULONG, PJ_BOOT_RESULT *);
} PJ_BOOT_INTERFACE;
