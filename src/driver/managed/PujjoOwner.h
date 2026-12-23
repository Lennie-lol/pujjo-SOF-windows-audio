/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include "PujjoRoute.h"
#include "../PujjoAudioBus.h"
#include "../peripheral/PujjoPeripheralInterface.h"

/* Proposed private interface on an ADSP PDO, not an Intel or CoolStar ABI.
 * The PCI owner is solely responsible for DMA containment, firmware, display
 * coexistence, DSP reset, fault mute, clock qualification and interrupt ACKs.
 * A query interface is NOT evidence that those obligations are satisfied.
 * No adapter, BAR, MDL or device address crosses this boundary. */
DEFINE_GUID(GUID_PUJJO_MANAGED_SOF,0xbce629d4,0xb5f5,0x4697,0xb0,0x9b,0x30,0x12,0xf5,0x95,0xcd,0x2e);

typedef struct {
    ULONG Role, GatewayBytes, GainCeilingQ31, ClockSettleMs;
    UCHAR Gateway[1848];
    PUJJO_PERIPHERAL_PROFILE Profile;
    /* Borrowed throughout this session, provider retains the reference. */
    PUJJO_PERIPHERAL_INTERFACE Peripheral;
} PJ_ROUTE_INFO;

/* Callback IRQL <= DISPATCH_LEVEL. Only ordinary nonpaged CPU scratch,
 * one whole period. Fill can lead completion by at most two periods.
 * On failure the owner must silence output and stop scheduling callbacks. */
typedef NTSTATUS (*PJ_FILL)(PVOID,ULONGLONG,PUCHAR,ULONG);
typedef NTSTATUS (*PJ_COMPLETE)(PVOID,ULONGLONG,PUCHAR,ULONG,ULONGLONG);

typedef struct {
    INTERFACE Header;
    USHORT Vendor, Device;
    /* Synchronous PASSIVE_LEVEL. Begin borrows a validated RI only until
     * return. Return an acknowledged cold notification, without BUSY.
     * Failed Begin unwinds internally, or returns a token for End. */
    NTSTATUS (*Begin)(PVOID, const UCHAR *, ULONG, PVOID *, PULONG, PULONG);
    /* Serialize with all other DSP clients. Success includes request DONE
     * and acknowledged reply. Copy the reply to CPU memory before ACK.
     * Only the requested FW_CONFIG and this client's graph are permitted. */
    NTSTATUS (*Exchange)(PVOID, const pj_ipc4_packet *, PULONG, PULONG, PUCHAR, ULONG, PULONG);
    NTSTATUS (*Describe)(PVOID, ULONG, PJ_ROUTE_INFO *);
    NTSTATUS (*Jack)(PVOID, ULONG, PBOOLEAN);
    /* Reserve allocates nonconflicting IDs and the private stream. Start
     * may call back inline. Stop synchronously drains ALL CPU callbacks,
     * even after failed Start, device loss, or failed hardware shutdown.
     * Release consumes the reservation, retaining unresolved DMA in the
     * controller owner. End consumes the session, including on failure.
     * These calls must remain safe after device loss without live MMIO. */
    NTSTATUS (*Reserve)(PVOID, ULONG, ULONG, pj_ids *, PVOID *);
    NTSTATUS (*Start)(PVOID, PVOID, PJ_FILL, PJ_COMPLETE);
    NTSTATUS (*Stop)(PVOID);
    NTSTATUS (*Release)(PVOID);
    NTSTATUS (*End)(PVOID);
} PJ_OWNER;

/* V3 shares the V1 CPU stream and lifetime operations only. Never invoke
 * V1 Begin/Exchange/Reserve on this interface. Same DMA, mute, removal
 * and display obligations. No provider or admission in this tree. */
DEFINE_GUID(GUID_PUJJO_MANAGED_IPC3,0xce7d8f8e,0x3569,0x41ec,0xa5,0x21,0xc0,0x8c,0x73,0x20,0xfa,0x65);
typedef struct {
    PJ_OWNER Common;
    /* Borrow only for duration of call. Cold ROM download from $CPD.
     * Copy fresh UPBOX FW_READY before BUSY/DONE ACK. Retain DSP in D0.
     * Poison token and mute on panic, reboot, timeout or lost interrupts. */
    NTSTATUS (*Cold)(PVOID,const UCHAR *,ULONG,PVOID *,PUCHAR,ULONG,PULONG);
    /* Install only muted pipeline 2 from the pinned topology. Return the
     * allocated PCM1P component. Borrow tplg and SSP0 DAI_CONFIG only for
     * this call. End destroys graph. ReservePhones must establish and
     * verify muted clocks before codec preparation. Start primes and
     * runs HDA before IPC START, Stop drains it after IPC STOP. */
    NTSTATUS (*Phones)(PVOID,const UCHAR *,ULONG,const UCHAR *,ULONG,PULONG);
    /* Own private 65536-byte HDA ring with 4096-byte periods. Adapt CPU
     * callback cadence without changing V1 lead bounds or QPC semantics.
     * Reject if the bridge or address-free HDA mode isn't supported. */
    NTSTATUS (*ReservePhones)(PVOID,ULONG,PULONG,PVOID *);
    /* Serialize DOWNBOX write, HIPCIDR BUSY and HIPCIDA DONE. Copy reply
     * before W1C. A separate HIPCTDR BUSY is never a completion. */
    NTSTATUS (*Request)(PVOID,const UCHAR *,ULONG,PUCHAR,ULONG,PULONG);
    /* Translate Q31 to qualified PGA2.0 limits. Zero requires hard mute. */
    NTSTATUS (*Level)(PVOID,ULONG);
} PJ_OWNER3;
