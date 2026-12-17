#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Compile the managed PCM callbacks with instrumented lock and event stand-ins."""
from pathlib import Path
import tempfile, os, shlex, subprocess

src=Path(__file__).resolve().parents[1]/'src/driver'
code=(src/'managed/PujjoManaged.c').read_text()
def extract(start,end):
    pos=code.index(start)
    return code[pos:code.index(end,pos)]
shim=r"""
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include "managed/PujjoRoute.h"
typedef unsigned char BOOLEAN,*PBOOLEAN,*PUCHAR;
typedef uint32_t ULONG,*PULONG;
typedef uint64_t ULONGLONG,*PULONGLONG;
typedef int NTSTATUS,KIRQL,KSPIN_LOCK,*PKEVENT;
typedef void VOID,*PVOID;
#define MAXULONGLONG UINT64_MAX
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_NOT_READY -1
#define STATUS_DATA_ERROR -2
#define STATUS_INVALID_PARAMETER -3
#define STATUS_DEVICE_PROTOCOL_ERROR -4
#define NT_SUCCESS(s) ((s)>=0)
#define InterlockedExchange(p,v) (*(p)=(v))
#define KeAcquireSpinLock(p,i) do { assert(!*(p)); *(p)=1; *(i)=2; } while(0)
#define KeReleaseSpinLock(p,i) do { assert(*(p) && (i)==2); *(p)=0; } while(0)
#define KeSetEvent(p,i,b) (++*(p))
typedef struct { struct {PVOID Context;} Header; BOOLEAN (*IsActive)(PVOID,PVOID); } PUJJO_PERIPHERAL_INTERFACE;
struct _SESSION {
    int Lost,Closing,Fault;
    struct {PUJJO_PERIPHERAL_INTERFACE Peripheral;} Info[PJ_ROLES];
};
"""
body=extract('typedef struct _SESSION SESSION;', 'struct _SESSION {')+extract(
    'static NTSTATUS Fault(', '/* No interleaving')+extract(
    'static NTSTATUS Period(', '/* Close producer')+extract(
    'static NTSTATUS Position(', 'static NTSTATUS Publish(')
cases=r"""
static int online=1;
static BOOLEAN active(PVOID context,PVOID owner) {
    assert(context==owner && ((STREAM *)owner)->Lock);
    return online;
}
int main(void) {
    SESSION s={0};
    ENDPOINT e={&s,PJ_PHONES,TRUE};
    unsigned char ring[768]={0},wire[384]={0};
    STREAM t={.Endpoint=&e,.Ring=ring,.Bytes=768,.Frames=48};
    PUJJO_PERIPHERAL_INTERFACE p={{&t},active};
    int event=0,bad=0;
    ULONG n,pos;
    ULONGLONG qpc;
    BOOLEAN more;
    s.Info[PJ_PHONES].Peripheral=s.Info[PJ_HEADSET].Peripheral=p;
    ring[1]=7; ring[385]=8;
    assert(!Notify(&t,&event,TRUE) && Notify(&t,&bad,TRUE)<0);
    assert(Fill(&t,0,wire,384)<0 && !wire[0]);
    Activate(&t,TRUE);
    assert(!Fill(&t,0,wire,384) && wire[0]==7);
    assert(!Fill(&t,1,wire,384) && wire[0]==8);
    assert(!Position(&e,&t,&pos) && !pos && !event);
    assert(!Complete(&t,0,NULL,0,10) && event==1);
    assert(!Position(&e,&t,&pos) && pos==384);
    Activate(&t,FALSE);
    assert(Complete(&t,1,NULL,0,12)<0 && event==1);
    t.Origin=t.Filled=t.Completed;
    Activate(&t,TRUE);
    assert(!Fill(&t,0,wire,384) && wire[0]==8);
    assert(!Complete(&t,0,NULL,0,14) && event==2 && !t.Position);
    assert(Notify(&t,&bad,FALSE)<0 && !Notify(&t,&event,FALSE));
    assert(Complete(&t,1,NULL,0,15)==STATUS_DATA_ERROR && s.Fault);
    s.Fault=0;
    assert(!Fill(&t,1,wire,384) && !Fill(&t,2,wire,384));
    assert(Fill(&t,3,wire,384)==STATUS_DATA_ERROR && s.Fault);
    s.Fault=0; t.Capture=TRUE; e.Role=PJ_HEADSET;
    t.Completed=t.Read=t.Origin=0;
    wire[0]=42;
    for (n=0;n<3;n++) assert(!Complete(&t,n,wire,384,100+n));
    assert(event==2 && ring[1]==42 && ring[385]==42);
    assert(!ReadPacket(&e,&t,&n,&qpc,&more) && n==1 && qpc==101 && more);
    assert(!ReadPacket(&e,&t,&n,&qpc,&more) && n==2 && qpc==102 && !more);
    assert(ReadPacket(&e,&t,&n,&qpc,&more)<0);
    wire[0]=77; s.Lost=1;
    assert(Position(&e,&t,&pos)<0 && Complete(&t,3,wire,384,103)<0 && ring[385]==42);
    s.Lost=0; s.Closing=1;
    assert(Complete(&t,3,wire,384,103)<0 && ring[385]==42);
    s.Closing=0; online=0;
    assert(Complete(&t,3,wire,384,103)<0 && s.Fault && ring[385]==42);
    online=1; s.Fault=0; t.Origin=t.Completed=UINT64_MAX;
    assert(Complete(&t,0,wire,384,104)<0 && s.Fault && !t.Lock && ring[385]==42);
    puts("PASS: render lookahead, completion cursor, event withdrawal, resume, capture overrun, loss and overflow");
}
"""
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'periods.c'
    p.write_text(shim+body+cases)
    sources=[src/(f+'.c') for f in ('managed/PujjoRoute','PujjoFirmwareCatalog',
        'PujjoDmaPlan','PujjoDmicProfile','PujjoIpc4Protocol')]
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        *shlex.split(os.environ.get('CFLAGS','')),'-I'+str(src),*sources,p,'-o',p.with_suffix('')],check=True)
    subprocess.run([p.with_suffix('')],check=True,timeout=10)
