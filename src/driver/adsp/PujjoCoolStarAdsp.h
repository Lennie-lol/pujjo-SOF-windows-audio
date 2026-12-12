/* SPDX-License-Identifier: BSD-3-Clause */
/* ABI derived from CoolStar sklhdaudbus adsp.h and fdo.h, tag 1.0.6
 * (76dbc244c36645796df03c53ddc6122e059e2d62). Copyright 2024 CoolStar.
 * See LICENSE-CoolStar.txt for the redistribution terms. */
#ifndef PUJJO_COOLSTAR_ADSP_H
#define PUJJO_COOLSTAR_ADSP_H

#include <ntddk.h>
#include <hdaudio.h>

static const GUID PujjoAdspInterfaceGuid = {
    0x752a2cae, 0x3455, 0x4d18, {0xa1, 0x84, 0x8b, 0x34, 0xb2, 0x26, 0x32, 0xce}
};

typedef struct {
    PVOID Base;
    ULONG Length;
} PJ_ADSP_BAR;

typedef struct {
    PVOID Data;
    UINT64 Length;
} PJ_ADSP_NHLT;

typedef LONG (*PJ_ADSP_IRQ_CALLBACK)(PVOID Context);

typedef struct {
    INTERFACE Header;
    USHORT ControllerDeviceId;
    NTSTATUS (*GetResources)(PVOID Context, PJ_ADSP_BAR *Hda, PJ_ADSP_BAR *Dsp,
                            PVOID *Processing, PJ_ADSP_NHLT *Nhlt, BUS_INTERFACE_STANDARD *Pci);
    NTSTATUS (*SetPowerState)(PVOID Context, DEVICE_POWER_STATE State);
    NTSTATUS (*RegisterInterrupt)(PVOID Context, PJ_ADSP_IRQ_CALLBACK Callback, PVOID Argument);
    NTSTATUS (*UnregisterInterrupt)(PVOID Context);
    NTSTATUS (*GetRenderStream)(PVOID Context, HDAUDIO_STREAM_FORMAT Format, PHANDLE Stream, PUCHAR Tag);
    NTSTATUS (*GetCaptureStream)(PVOID Context, HDAUDIO_STREAM_FORMAT Format, PHANDLE Stream, PUCHAR Tag);
    NTSTATUS (*FreeStream)(PVOID Context, HANDLE Stream);
    NTSTATUS (*PrepareDsp)(PVOID Context, HANDLE Stream, unsigned int Bytes, int Fragments, PVOID *Bdl);
    NTSTATUS (*CleanupDsp)(PVOID Context, HANDLE Stream);
    VOID (*TriggerDsp)(PVOID Context, HANDLE Stream, LONG Start);
    UINT32 (*StreamPosition)(PVOID Context, HANDLE Stream);
    VOID (*EnableSpib)(PVOID Context, HANDLE Stream, UINT32 Credit);
    VOID (*DisableSpib)(PVOID Context, HANDLE Stream);
} PJ_ADSP_INTERFACE_V1;

C_ASSERT(sizeof(INTERFACE) == 32);
C_ASSERT(sizeof(PJ_ADSP_BAR) == 16);
C_ASSERT(FIELD_OFFSET(PJ_ADSP_INTERFACE_V1, ControllerDeviceId) == 32);
C_ASSERT(FIELD_OFFSET(PJ_ADSP_INTERFACE_V1, GetResources) == 40);
C_ASSERT(FIELD_OFFSET(PJ_ADSP_INTERFACE_V1, DisableSpib) == 136);
C_ASSERT(sizeof(PJ_ADSP_INTERFACE_V1) == 144);

#endif
