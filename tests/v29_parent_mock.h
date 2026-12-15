// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <mutex>
#include <atomic>
using ULONG = uint32_t;
using USHORT = uint16_t;
struct LARGE_INTEGER { int64_t QuadPart; };
#define STATUS_IO_DEVICE_ERROR -13
#define STATUS_DEVICE_PROTOCOL_ERROR -14
#define STATUS_REVISION_MISMATCH -15
#define STATUS_IO_TIMEOUT -16
#define KeMemoryBarrier() std::atomic_thread_fence(std::memory_order_seq_cst)
inline uint64_t ticks;
inline uint64_t KeQueryInterruptTime() { return ticks; }
inline void KeDelayExecutionThread(int, bool, LARGE_INTEGER *delay) { ticks -= delay->QuadPart; }
#define KernelMode 0
using AccessHook = void (*)(void *, unsigned, ULONG, bool);
inline AccessHook accessHook;
template<typename T> T readReg(T *ptr) {
    if (accessHook) accessHook(ptr, sizeof(T), 0, false);
    T v; memcpy(&v, ptr, sizeof(v)); return v;
}
template<typename T> void writeReg(T *ptr, T v) {
    if (accessHook) accessHook(ptr, sizeof(T), v, true);
    else memcpy(ptr, &v, sizeof(v));
}
#define READ_REGISTER_USHORT(p) readReg(p)
#define READ_REGISTER_ULONG(p) readReg(p)
#define READ_REGISTER_UCHAR(p) readReg(p)
#define WRITE_REGISTER_UCHAR(p,v) writeReg(p,v)
#define WRITE_REGISTER_USHORT(p,v) writeReg(p,v)
#define WRITE_REGISTER_ULONG(p,v) writeReg(p,v)
using UINT64 = uint64_t;
using LONG64 = int64_t;
using LONG = int32_t;
using UCHAR = unsigned char;
using PUCHAR = UCHAR *;
using PVOID = void *;
using VOID = void;
using PMDL = void *;
using PDEVICE_OBJECT = void *;
using SIZE_T = size_t;
using NTSTATUS = int;
using BOOLEAN = bool;
using KMUTEX = std::mutex;
using PADSP_INTERRUPT_CALLBACK = int (*)(PVOID);
struct INTERFACE {
    unsigned Size, Version;
    void *Context;
    void (*InterfaceReference)(PVOID);
    void (*InterfaceDereference)(PVOID);
};
union PHYSICAL_ADDRESS { UINT64 QuadPart; struct { ULONG LowPart, HighPart; }; };
struct DEVICE_DESCRIPTION {
    ULONG Version, InterfaceType, DmaAddressWidth, MaximumLength;
    BOOLEAN Master, ScatterGather;
};
struct Adapter;
using PDMA_ADAPTER = Adapter *;
struct Ops { void (*PutDmaAdapter)(PDMA_ADAPTER); };
struct Adapter { Ops *DmaOperations; };
#define DEFINE_GUID(...)
#define MAXUINT64 UINT64_MAX
#define TRUE true
#define FALSE false
#define PASSIVE_LEVEL 0
#define NTAPI
#define BDL_SIZE 4096
#define PAGE_SIZE 4096
#define DEVICE_DESCRIPTION_VERSION3 3
#define PCIBus 5
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_INVALID_DEVICE_STATE -2
#define STATUS_NOT_SUPPORTED -3
#define STATUS_NO_SUCH_DEVICE -4
#define STATUS_INTEGER_OVERFLOW -5
#define STATUS_DEVICE_CONFIGURATION_ERROR -6
#define STATUS_DEVICE_NOT_READY -7
#define STATUS_DEVICE_BUSY -8
#define STATUS_INVALID_HANDLE -9
#define STATUS_INVALID_BUFFER_SIZE -10
#define STATUS_INVALID_IMAGE_FORMAT -11
#define STATUS_INSUFFICIENT_RESOURCES -12
#define NT_SUCCESS(s) ((s)>=0)
#define KeGetCurrentIrql() 0
#define KeWaitForSingleObject(l,a,b,c,d) (l)->lock()
#define KeReleaseMutex(l,x) (l)->unlock()
#define WdfDeviceWdmGetPhysicalDevice(d) (d)
#define ExAllocatePool2(f,n,t) malloc(n)
#define ExFreePoolWithTag(p,t) free(p)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define InterlockedCompareExchange(p,v,c) __sync_val_compare_and_swap(p,c,v)
#define InterlockedExchange(p,v) __sync_lock_test_and_set(p,v)
#define InterlockedIncrement64(p) __sync_add_and_fetch(p,1)
#include "PujjoParent.h"
struct Entry { ULONG lowAddr, highAddr, len, ioc; };
using PHDAC_BDLENTRY = Entry *;
struct _HDAC_STREAM {
    _FDO_CONTEXT *FdoContext;
    void *PdoContext, *mdlBuf;
    BOOLEAN Reserved, running, irqReceived;
    struct { void *IsrCallback; } isr;
    ULONG streamTag, idx, bufSz, numBlocks;
    Entry *bdl;
    SOF_MDL_DMA_BUFFER Audio, Descriptor;
};
using HDAC_STREAM = _HDAC_STREAM;
using PHDAC_STREAM = HDAC_STREAM *;
struct _FDO_CONTEXT {
    PJ_PARENT Parent;
    ULONG venId, devId, numStreams, captureStreams, playbackStreams;
    ULONG captureIndexOff, playbackIndexOff;
    BOOLEAN is64BitOK, ControllerEnabled;
    struct { ULONG Len; struct { PUCHAR baseptr; } Base; } m_BAR0, m_BAR4;
    PUCHAR ppcap, spbcap;
    void *WdfDevice, *posbuf;
    std::mutex Interrupt;
    HDAC_STREAM *streams;
    PADSP_INTERRUPT_CALLBACK dspInterruptCallback;
    void *dspInterruptContext;
};
using PFDO_CONTEXT = _FDO_CONTEXT *;
inline int refs, idle, idleStatus, flushes;
inline thread_local bool locked;
#define WdfInterruptAcquireLock(l) ((l).lock(), locked=true)
#define WdfInterruptReleaseLock(l) (locked=false,(l).unlock())
inline void KeFlushQueuedDpcs() { assert(!locked); ++flushes; }
inline void WdfObjectReference(void *) { ++refs; }
inline void WdfObjectDereference(void *) { assert(refs--); }
inline int WdfDeviceStopIdle(void *, bool wait) { assert(!wait); if(idleStatus>=0) ++idle; return idleStatus; }
inline void WdfDeviceResumeIdle(void *) { assert(idle--==1); }
PDMA_ADAPTER IoGetDmaAdapter(PDEVICE_OBJECT, DEVICE_DESCRIPTION *, ULONG *);
