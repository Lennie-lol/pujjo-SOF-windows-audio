/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include "PujjoMdlDma.h"

#include "PujjoStageInterface.h"

struct PJ_PARENT {
    KMUTEX Lifecycle;
    PDMA_ADAPTER Adapter;
    UINT64 HdaBar, DspBar; // assigned PCI memory resources, never DMA addresses
    volatile LONG Lost, Closing;
    ULONG BootPublished, FirmwareBytes;
    USHORT ExpectedVersion[4];
    BOOLEAN BootOnly;
    BOOLEAN PositionPublished;
    BOOLEAN PositionDetached;
    BOOLEAN BootFault;
    BOOLEAN Online;
    BOOLEAN IdleHeld;
    BOOLEAN Exposed;
    PJ_TOKEN Token;
    ULONG Capture, Playback;
    SOF_MDL_DMA_BUFFER Corb, Rirb, Position;
    SOF_MDL_DMA_BUFFER Firmware, FirmwareBdl, Sink, SinkBdl;
};

struct _FDO_CONTEXT;
struct _HDAC_STREAM;
PJ_BOOT_INTERFACE PjBootInterface(_FDO_CONTEXT *);
PJ_STAGE_INTERFACE PjInterface(_FDO_CONTEXT *);
NTSTATUS PjPrepare(_FDO_CONTEXT *);
NTSTATUS PjPrepareBoot(_FDO_CONTEXT *);
NTSTATUS PjOnline(_FDO_CONTEXT *);
VOID PjRevoke(_FDO_CONTEXT *, BOOLEAN);
NTSTATUS PjReleaseHardware(_FDO_CONTEXT *);
NTSTATUS PjControllerAdmission(_FDO_CONTEXT *);
NTSTATUS PjLegacyInterrupt(_FDO_CONTEXT *, PADSP_INTERRUPT_CALLBACK, PVOID);
NTSTATUS PjCodecBuffer(_HDAC_STREAM *, ULONG, SIZE_T);
NTSTATUS PjFreeCodecBuffer(_HDAC_STREAM *, PMDL, SIZE_T);
