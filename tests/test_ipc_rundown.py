#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Compile the driver's IPC lifecycle with strict rundown and lock doubles."""
from pathlib import Path
import os, subprocess, tempfile

root = Path(__file__).resolve().parents[1]
ipc = (root / "src/driver/Ipc.c").read_text()
body = ipc[ipc.index("static BOOLEAN SofIpcAcquire("):ipc.index("/* 54C8 uses cAVS.")]
device = (root / "src/driver/Device.c").read_text()
failure = device.split("PreparationFailed:", 1)[1].split("return status;", 1)[0]
assert failure.index("SofIpcCleanup(ctx)") < failure.index("SofUnmapPreparedBars(ctx)")
shim = r"""
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#define _In_
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_INVALID_DEVICE_STATE -1
#define STATUS_INSUFFICIENT_RESOURCES -2
#define SOF_IPC_MAX_PAYLOAD 4096
#define SOF_FW_BOOT_NOT_STARTED 0
#define SOF_FW_BOOT_FAILED 1
#define RtlZeroMemory(p,n) memset(p,0,n)
#define KeInitializeEvent(p,t,v) (*(p)=(v))
#define KeSetEvent(p,i,w) (*(p)=1)
#define KeWaitForSingleObject(m,a,b,c,d) assert(!(*(m))++)
#define KeReleaseMutex(m,w) assert((*(m))--==1)
#define KeAcquireSpinLock(l,i) ((void)(i),assert(!(*(l))++))
#define KeReleaseSpinLock(l,i) assert((*(l))--==1)
#define SofDeviceRemoved(c) ((c)->removed)
#define ExAllocatePool2(f,n,t) (fail?NULL:calloc(1,n))
#define ExFreePoolWithTag(p,t) (assert(c.IpcRundown==-2),++freed,free(p))
#define ExInitializeRundownProtection(r) (assert(!init++),assert(*(r)==0))
#define ExReInitializeRundownProtection(r) (assert(*(r)==-2),*(r)=0,++reinit)
#define ExAcquireRundownProtection(r) (assert(init && *(r)>=0),++*(r))
#define ExRundownCompleted(r) (assert(*(r)==-1),*(r)=-2)
typedef int BOOLEAN, NTSTATUS, KIRQL;
typedef void VOID;
typedef struct {
 int IpcLifecycle,IpcLock,IpcAccepting,IpcRundownUsed,IpcRundown,removed;
 int IpcTxBusy,IpcReplyReady,IpcFaulted,IpcRequestPrimary,FwState;
 int IpcReplyEvent,FwReadyEvent,ReplyBufferSize;
 void *ReplyBuffer,*PendingReply;
} CTX,*PSOF_DEVICE_CONTEXT;
static CTX c;
static int init,reinit,fail,freed,waits;
static BOOLEAN SofIpcAcquire(PSOF_DEVICE_CONTEXT);
static void ExWaitForRundownProtectionRelease(int *r) {
 assert(c.IpcLifecycle && !c.IpcLock && c.ReplyBuffer);
 assert(c.IpcFaulted && c.FwReadyEvent && c.IpcReplyEvent);
 assert(!SofIpcAcquire(&c));
 assert(*r==1); /* blocked sender wakes and releases the final reference */
 --*r; *r=-1; ++waits;
}
"""
cases = r"""
int main(void) {
 assert(!SofIpcAcquire(&c));
 SofIpcCleanup(&c);
 fail=1;
 assert(SofIpcInitialize(&c)==-2 && !init && !c.ReplyBufferSize);
 SofIpcCleanup(&c);
 fail=0;
 for(int i=1;i<=3;i++) {
   assert(!SofIpcInitialize(&c) && !c.IpcFaulted && !c.IpcReplyEvent);
   assert(SofIpcInitialize(&c)==-1 && SofIpcAcquire(&c));
   if(i==3) { c.removed=1; assert(!SofIpcAcquire(&c)); }
   if(i!=2) { SofIpcQuiesce(&c); SofIpcQuiesce(&c); }
   SofIpcCleanup(&c); SofIpcCleanup(&c);
   assert(!SofIpcAcquire(&c) && !c.ReplyBuffer && !c.ReplyBufferSize);
   assert(!c.IpcLifecycle && waits==i && freed==i && reinit==i-1);
 }
 assert(SofIpcInitialize(&c)==-1 && !c.ReplyBuffer);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    c = Path(tmp) / "ipc.c"
    exe = c.with_suffix(".exe")
    c.write_text(shim + body + cases)
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True, timeout=15)
print("PASS: failed allocation, cancellation, rundown, cleanup and reprepare")
