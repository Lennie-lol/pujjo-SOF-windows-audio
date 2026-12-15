// SPDX-License-Identifier: BSD-3-Clause
#include "driver.h"
#include <thread>
#include "PujjoParentLoader.h"
#include "PujjoParentLoader.inl"
static _FDO_CONTEXT f{};
static HDAC_STREAM streams[10]{};
static int maps, live, putCount, failAt, aliasAt, lossAt;
static bool direction[256];
static void put(PDMA_ADAPTER) { assert(!live && !idle); ++putCount; }
static Ops ops{put};
static Adapter adapter{&ops};
PDMA_ADAPTER IoGetDmaAdapter(PDEVICE_OBJECT pci, DEVICE_DESCRIPTION *d, ULONG *)
{
    assert(pci==&f && d->Version==3 && d->Master && d->ScatterGather);
    assert(d->InterfaceType==PCIBus && d->DmaAddressWidth==64);
    return &adapter;
}
extern "C" NTSTATUS PjMapPrivate(PDMA_ADAPTER a, ULONG n, BOOLEAN wide,
                                 BOOLEAN writes, SOF_MDL_DMA_BUFFER *m)
{
    assert(a==&adapter && wide && !locked && !m->Pages);
    if (++maps==failAt) return -50;
    if (maps==lossAt) InterlockedExchange(&f.Parent.Lost,1);
    direction[maps]=writes;
    m->MappedBytes=(n+4095u)&~4095u;
    m->SystemAddress=m->Pages=calloc(1,m->MappedBytes);
    m->LogicalAddress.QuadPart=maps==aliasAt ? f.Parent.Corb.LogicalAddress.QuadPart :
        0x300000000ULL + 0x100000ULL*maps;
    m->MappingCreated=true;
    ++live;
    return 0;
}
extern "C" void PjUnmapPrivate(PDMA_ADAPTER a, SOF_MDL_DMA_BUFFER *m)
{
    assert(!locked && a==&adapter && m->MappingCreated && live>0);
    free(m->Pages); *m={}; --live;
}
extern "C" NTSTATUS SofLoadFirmwareFile(const wchar_t *, PVOID *, ULONG *) {
    assert(false && "Gate must deny before file I/O"); return STATUS_NOT_SUPPORTED;
}
extern "C" VOID SofFreeFirmwareBuffer(PVOID) { assert(false); }
