/* SPDX-License-Identifier: BSD-3-Clause */
/* Persistent, single-route IPC3 or IPC4 audio client. A separate qualified controller
 * owner is required. No physical activation in this source-only build. */
#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>
#include "PujjoOwner.h"
#include "PujjoIpc3.h"
NTSTATUS PjReadIpc3(BOOLEAN,PVOID *);
#include "PujjoBoardGuard.h"

NTSTATUS PjControllerAdmission(PVOID);
NTSTATUS SofLoadFirmwareFile(PCWSTR,PVOID *,ULONG *);
VOID SofFreeFirmwareBuffer(PVOID);
NTSTATUS PjValidateImage(PUCHAR,ULONG,ULONG *,ULONG *,USHORT *);

typedef struct _SESSION SESSION;
typedef struct { SESSION *Parent; ULONG Role; BOOLEAN Available; } ENDPOINT;
typedef struct {
    ENDPOINT *Endpoint;
    KSPIN_LOCK Lock;
    PUCHAR Ring;
    PKEVENT Event;
    ULONG Bytes, Frames, Position, State;
    ULONGLONG Origin, Filled, Completed, Read, Time[2];
    BOOLEAN Active, Capture;
    PVOID Reserved;
    BOOLEAN Started, Created, Powered;
} STREAM;

struct _SESSION {
    WDFDEVICE Device;
    KMUTEX Control;
    PJ_OWNER Owner;
    PJ_OWNER3 V3;
    BOOLEAN Ipc3, Triggered;
    ULONG Component, Tag;
    PVOID Token;
    volatile LONG Closing, Lost, Fault;
    BOOLEAN Referenced, Attempted, Online;
    pj_modules Modules;
    pj_ipc4_boot_caps Caps;
    UCHAR Inbox[PJ_IPC4_MAX_MAILBOX_PAYLOAD];
    ENDPOINT Endpoints[PJ_ROLES];
    PJ_ROUTE_INFO Info[PJ_ROLES];
    STREAM *Stream;
    pj_route Graph;
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SESSION, Session)

#define TAG '23JP'
static BOOLEAN Live(SESSION *s)
{
    return s->Online && !s->Closing && !s->Lost && !s->Fault;
}

static NTSTATUS Fault(SESSION *s,NTSTATUS error)
{
    InterlockedExchange(&s->Fault,1);
    return NT_SUCCESS(error)?STATUS_DEVICE_PROTOCOL_ERROR:error;
}

/* No interleaving commands, including across service failure. Firmware
 * errors and ambiguous transport results both poison this power epoch. */
static NTSTATUS Send(SESSION *s, pj_ipc4_packet *q, BOOLEAN config)
{
    ULONG primary=0,extension=0,n=0,size=0;
    NTSTATUS status;
    if (!s->Token || s->Lost || s->Fault || pj_ipc4_validate(q)!=PJ_IPC4_VALID)
        return STATUS_DEVICE_NOT_READY;
    status=s->Owner.Exchange(s->Token,q,&primary,&extension,
        config?s->Inbox:NULL,config?sizeof(s->Inbox):0,&n);
    if (status!=STATUS_SUCCESS || s->Lost || !pj_ipc4_reply_matches(q->primary,primary) ||
        (primary&0xffffffu)) return Fault(s,status);
    if (!config) return n?Fault(s,STATUS_DEVICE_PROTOCOL_ERROR):STATUS_SUCCESS;
    if (pj_ipc4_large_reply_size(q->extension,extension,sizeof(s->Inbox),&size) ||
        n!=size || (n&3) || pj_ipc4_fw_boot_caps(s->Inbox,n,4096,1,&s->Caps))
        return Fault(s,STATUS_DEVICE_PROTOCOL_ERROR);
    return STATUS_SUCCESS;
}

static NTSTATUS Request3(SESSION *s,ULONG cmd)
{
    pj3_request q;
    UCHAR reply[20]={0};
    ULONG n=0;
    NTSTATUS status;
    if (!Live(s) || !s->Token || !pj3_encode(&q,cmd,s->Component,s->Tag))
        return Fault(s,STATUS_DEVICE_NOT_READY);
    status=s->V3.Request(s->Token,(const UCHAR *)&q,q.word[0],reply,sizeof(reply),&n);
    if (status!=STATUS_SUCCESS || !Live(s) || !pj3_reply(&q,reply,n))
        return Fault(s,status);
    return STATUS_SUCCESS;
}

static NTSTATUS Command(SESSION *s,enum pj_edge op,ULONG gain)
{
    pj_ipc4_packet q;
    if (s->Ipc3) {
        NTSTATUS status;
        if (!Live(s) || op!=PJ_GAIN || gain>s->Info[PJ_PHONES].GainCeilingQ31)
            return Fault(s,STATUS_DEVICE_NOT_READY);
        status=s->V3.Level(s->Token,gain);
        if (status!=STATUS_SUCCESS || !Live(s)) return Fault(s,status);
        return STATUS_SUCCESS;
    }
    if (!pj_command(&s->Graph,op,gain,&q)) return Fault(s,STATUS_INVALID_PARAMETER);
    return Send(s,&q,FALSE);
}

static BOOLEAN Profile(SESSION *s,ULONG role)
{
    PJ_ROUTE_INFO *r=&s->Info[role];
    PUJJO_PERIPHERAL_INTERFACE *p=&r->Peripheral;
    pj_ids ids={0,1,0,1,0};
    if (r->Role!=role || r->Profile.BoardQualified!=1 || !r->GainCeilingQ31 || r->GainCeilingQ31>0x7fffffffu ||
        (s->Ipc3 ? (role!=PJ_PHONES || !pj_geometry(role,r->Gateway,r->GatewayBytes)) :
         !pj_route_build(&s->Graph,&s->Modules,&ids,role,r->Gateway,r->GatewayBytes))) return FALSE;
    if (role==PJ_ARRAY) return TRUE;
    if (p->Header.Size!=sizeof(*p) ||
        p->Header.Version!=PUJJO_PERIPHERAL_CONTROL_VERSION || !p->Header.Context ||
        !p->Prepare || !p->Shutdown || !p->IsActive) return FALSE;
    if (role==PJ_SPEAKER) return p->Kind==PUJJO_CONTROL_AMP &&
        r->Profile.CalibrationMs>=300 && r->Profile.CalibrationMs<=1000 &&
        (r->Profile.SdbPolarity==PujjoAnalogSdbActiveLow ||
         r->Profile.SdbPolarity==PujjoAnalogSdbActiveHigh);
    return p->Kind==PUJJO_CONTROL_CODEC && p->ReadJack && r->ClockSettleMs &&
        r->ClockSettleMs<=500 && r->Profile.Codec.board_qualified==1 &&
        r->Profile.Codec.jd1_qualified==1 && r->Profile.Codec.routes==
        (role==PJ_PHONES?PJ5682S_ROUTE_DAC:PJ5682S_ROUTE_ADC) &&
        r->Profile.Codec.mclk_hz==19200000 && r->Profile.Codec.bclk_hz==2400000 &&
        r->Profile.Codec.lrclk_hz==48000 && r->Profile.Codec.slot_bits==25 &&
        !r->Profile.Codec.inverted_bclk && r->Profile.Codec.pll2_qualified==1 &&
        r->Profile.Codec.analog_path_prepared_muted==1 &&
        r->Profile.Codec.pll2_settle_ms && r->Profile.Codec.pll2_settle_ms<=500 &&
        r->Profile.CodecAnalog.count && r->Profile.CodecAnalog.count<=PJ5682S_MAX_ANALOG_STEPS;
}

/* Control mutex held. CloseLocked consumes even a failed Cold token.
 * A boot-only session remains online when the owner lacks a qualified
 * headset description. No endpoint is published in that case. */
static NTSTATUS Begin3(SESSION *s,PVOID ri,PVOID tplg)
{
    pj3_dai dai;
    UCHAR ready[PJ3_READY]={0};
    ULONG n=0;
    NTSTATUS status;
    if (s->Lost || s->Closing || PjControllerAdmission(NULL)!=STATUS_SUCCESS ||
        !pj3_image(ri,PJ3_IMAGE)) return STATUS_DEVICE_NOT_READY;
    status=s->V3.Cold(s->Owner.Header.Context,(PUCHAR)ri+PJ3_PREFIX,PJ3_IMAGE-PJ3_PREFIX,
                      &s->Token,ready,sizeof(ready),&n);
    if (status!=STATUS_SUCCESS || !s->Token || s->Lost || s->Closing || !pj3_ready(ready,n))
        return Fault(s,status);
    status=s->Owner.Describe(s->Token,PJ_PHONES,&s->Info[PJ_PHONES]);
    if (s->Lost || s->Closing) return STATUS_NO_SUCH_DEVICE;
    if (status==STATUS_SUCCESS) {
        if (!Profile(s,PJ_PHONES)) return STATUS_DEVICE_CONFIGURATION_ERROR;
        s->Component=MAXULONG;
        pj3_ssp0(&dai);
        status=s->V3.Phones(s->Token,tplg,49907,(const UCHAR *)&dai,sizeof(dai),&s->Component);
        if (status!=STATUS_SUCCESS || s->Lost || s->Closing || s->Component==MAXULONG)
            return Fault(s,status);
        s->Endpoints[PJ_PHONES].Parent=s;
        s->Endpoints[PJ_PHONES].Role=PJ_PHONES;
        s->Endpoints[PJ_PHONES].Available=TRUE;
    } else if (status!=STATUS_NOT_SUPPORTED && status!=STATUS_NOT_FOUND) return Fault(s,status);
    s->Online=TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS Begin(SESSION *s,PUCHAR image,ULONG bytes)
{
    pj_ipc4_packet q;
    USHORT version[4];
    ULONG off,length,h=0,x=0,role,available=0;
    NTSTATUS status=PjValidateImage(image,bytes,&off,&length,version);
    if (status!=STATUS_SUCCESS || off>=bytes || length!=bytes-off ||
        !pj_load_modules(image,bytes,&s->Modules)) return STATUS_INVALID_IMAGE_FORMAT;
    if (s->Lost || s->Closing || PjControllerAdmission(NULL)!=STATUS_SUCCESS)
        return STATUS_DEVICE_NOT_READY;
    status=s->Owner.Begin(s->Owner.Header.Context,image,bytes,&s->Token,&h,&x);
    if (status!=STATUS_SUCCESS || !s->Token || s->Lost || !pj_ipc4_is_cold_fw_ready(h,x))
        return Fault(s,status);
    if (pj_ipc4_large_config_get(0,0,7,sizeof(s->Inbox),&q)) return STATUS_INVALID_PARAMETER;
    status=Send(s,&q,TRUE);
    if (status!=STATUS_SUCCESS) return status;
    if (!RtlEqualMemory(version,s->Caps.version,sizeof(version))) return STATUS_REVISION_MISMATCH;
    for (role=0;role<PJ_ROLES;role++) {
        if (s->Lost || s->Closing) return STATUS_NO_SUCH_DEVICE;
        status=s->Owner.Describe(s->Token,role,&s->Info[role]);
        if (status==STATUS_NOT_SUPPORTED || status==STATUS_NOT_FOUND) continue;
        if (status!=STATUS_SUCCESS) return Fault(s,status);
        if (!Profile(s,role)) continue;
        s->Endpoints[role].Parent=s;
        s->Endpoints[role].Role=role;
        s->Endpoints[role].Available=TRUE;
        available++;
    }
    if (!available || s->Lost || s->Closing) return STATUS_DEVICE_CONFIGURATION_ERROR;
    s->Online=TRUE;
    return STATUS_SUCCESS;
}

/* The spin lock protects CPU buffers, period counters and event lifetime.
 * It never covers an owner call, codec operation or wait. */
static NTSTATUS Period(STREAM *t,ULONGLONG seq,PUCHAR scratch,ULONG bytes,
                       ULONGLONG qpc,BOOLEAN fill)
{
    KIRQL irql;
    ULONG half=t->Bytes/2,role=t->Endpoint->Role;
    SESSION *s=t->Endpoint->Parent;
    NTSTATUS result=STATUS_DEVICE_NOT_READY;
    KeAcquireSpinLock(&t->Lock,&irql);
    if (t->Active && !s->Lost && !s->Closing && !s->Fault) {
        PUJJO_PERIPHERAL_INTERFACE *p=&s->Info[role].Peripheral;
        /* IsActive is an atomic snapshot, valid at DISPATCH_LEVEL. */
        BOOLEAN valid=seq<MAXULONGLONG-t->Origin &&
            (role==PJ_ARRAY || p->IsActive(p->Header.Context,t));
        seq+=t->Origin;
        valid=valid && (fill?
            (!t->Capture && seq==t->Filled && seq-t->Completed<2):
            (seq==t->Completed && (t->Capture || seq<t->Filled)));
        if (valid && (fill || t->Capture))
            valid=(BOOLEAN)pj_period(role,t->Frames,t->Ring+(ULONG)(seq&1)*half,
                                     half,scratch,bytes);
        if (!valid) result=Fault(s,STATUS_DATA_ERROR);
        else if (fill) { t->Filled++; result=STATUS_SUCCESS; }
        else {
            t->Time[seq&1]=qpc;
            t->Completed++;
            t->Position=(t->Completed&1)?half:0;
            if (t->Event) KeSetEvent(t->Event,IO_NO_INCREMENT,FALSE);
            result=STATUS_SUCCESS;
        }
    }
    KeReleaseSpinLock(&t->Lock,irql);
    return result;
}
static NTSTATUS Fill(PVOID ctx,ULONGLONG n,PUCHAR p,ULONG b)
{ return Period(ctx,n,p,b,0,TRUE); }
static NTSTATUS Complete(PVOID ctx,ULONGLONG n,PUCHAR p,ULONG b,ULONGLONG qpc)
{ return Period(ctx,n,p,b,qpc,FALSE); }

static VOID Activate(STREAM *t,BOOLEAN active)
{
    KIRQL irql;
    KeAcquireSpinLock(&t->Lock,&irql);
    t->Active=active;
    KeReleaseSpinLock(&t->Lock,irql);
}

/* Close producer first. Even on lost hardware Stop must synchronously
 * withdraw the callback. Release and End keep DMA in the bus owner. */
static NTSTATUS Stop(SESSION *s,STREAM *t)
{
    PUJJO_PERIPHERAL_INTERFACE *p=&s->Info[t->Endpoint->Role].Peripheral;
    BOOLEAN bad=FALSE;
    Activate(t,FALSE);
    if (t->Created && !s->Lost && !s->Fault && Command(s,PJ_GAIN,0)!=STATUS_SUCCESS) bad=TRUE;
    if (t->Powered) {
        if (p->Shutdown(p->Header.Context,t)!=STATUS_SUCCESS) bad=TRUE;
        t->Powered=FALSE;
    }
    if (s->Triggered) {
        if (Live(s) && Request3(s,PJ3_STOP)!=STATUS_SUCCESS) bad=TRUE;
        s->Triggered=FALSE;
    }
    if (t->Started) {
        if (s->Owner.Stop(t->Reserved)!=STATUS_SUCCESS) bad=TRUE;
        t->Started=FALSE;
    }
    if (t->Created && !s->Lost && !s->Fault) {
        if (s->Ipc3) {
            if (Live(s) && Request3(s,PJ3_FREE)!=STATUS_SUCCESS) bad=TRUE;
        } else if (Command(s,PJ_PAUSE,0)!=STATUS_SUCCESS || Command(s,PJ_RESET,0)!=STATUS_SUCCESS ||
            Command(s,PJ_DELETE,0)!=STATUS_SUCCESS) bad=TRUE;
    }
    t->Created=FALSE;
    if (t->Reserved) {
        if (s->Owner.Release(t->Reserved)!=STATUS_SUCCESS) bad=TRUE;
        t->Reserved=NULL;
    }
    return bad?Fault(s,STATUS_IO_DEVICE_ERROR):
        (s->Lost || s->Fault?STATUS_DEVICE_NOT_READY:STATUS_SUCCESS);
}

static NTSTATUS Run(SESSION *s,STREAM *t)
{
    static const enum pj_edge ops[]={PJ_CREATE,PJ_SOURCE,PJ_LEVEL,PJ_SINK,PJ_BIND_IN,
                                     PJ_BIND_OUT,PJ_PAUSE,PJ_RUN};
    ULONG i,role=t->Endpoint->Role;
    PJ_ROUTE_INFO *r=&s->Info[role];
    PUJJO_PERIPHERAL_INTERFACE *p=&r->Peripheral;
    pj_ids ids={0};
    NTSTATUS status;
    if (s->Ipc3) {
        if (role!=PJ_PHONES || !Live(s)) return STATUS_DEVICE_NOT_READY;
        s->Tag=0;
        status=s->V3.ReservePhones(s->Token,t->Frames,&s->Tag,&t->Reserved);
        if (status!=STATUS_SUCCESS || !t->Reserved) return Fault(s,status);
        status=Command(s,PJ_GAIN,0);
        if (status!=STATUS_SUCCESS) return status;
        status=Request3(s,PJ3_PARAMS);
        if (status!=STATUS_SUCCESS) return status;
        t->Created=TRUE;
    } else {
        status=s->Owner.Reserve(s->Token,role,t->Frames,&ids,&t->Reserved);
        if (status!=STATUS_SUCCESS || !t->Reserved) return Fault(s,status);
        if (ids.pipeline>=s->Caps.max_pipelines ||
            !pj_route_build(&s->Graph,&s->Modules,&ids,role,r->Gateway,r->GatewayBytes))
            return Fault(s,STATUS_DEVICE_CONFIGURATION_ERROR);
        for (i=0;i<RTL_NUMBER_OF(ops);i++) {
            if (!Live(s)) return STATUS_DEVICE_NOT_READY;
            status=Command(s,ops[i],0);
            if (status!=STATUS_SUCCESS) return status;
            if (!i) t->Created=TRUE;
        }
    }
    if (!Live(s)) return STATUS_DEVICE_NOT_READY;
    if (role!=PJ_ARRAY) {
        PUJJO_PERIPHERAL_PROFILE profile=r->Profile;
        if (role!=PJ_SPEAKER) {
            LARGE_INTEGER interval;
            interval.QuadPart=-10000LL*r->ClockSettleMs;
            KeDelayExecutionThread(KernelMode,FALSE,&interval);
        }
        if (!Live(s)) return STATUS_DEVICE_NOT_READY;
        profile.DspMuted=profile.Codec.dsp_muted=profile.GainLimitApplied=1;
        t->Powered=TRUE;
        status=p->Prepare(p->Header.Context,t,&profile);
        if (status!=STATUS_SUCCESS || !Live(s)) return Fault(s,status);
        if (role!=PJ_SPEAKER) {
            pj5682s_jack jack=PJ5682S_JACK_ABSENT;
            status=p->ReadJack(p->Header.Context,t,
                role==PJ_HEADSET?Pj5682sJackClassify:Pj5682sJackPresence,&jack);
            if (status!=STATUS_SUCCESS) return Fault(s,status);
            if (jack==PJ5682S_JACK_ABSENT || (role==PJ_HEADSET && jack!=PJ5682S_JACK_HEADSET))
                return STATUS_DEVICE_NOT_CONNECTED;
        }
    }
    if (!Live(s) || (t->Powered && !p->IsActive(p->Header.Context,t))) return STATUS_DEVICE_NOT_READY;
    Activate(t,TRUE);
    t->Started=TRUE;
    status=s->Owner.Start(t->Reserved,t,t->Capture?NULL:Fill,Complete);
    if (status!=STATUS_SUCCESS || !Live(s) || (t->Powered && !p->IsActive(p->Header.Context,t)))
        return Fault(s,status);
    /* Linux ipc3_pcm_ops leaves ipc_first_on_start clear. */
    if (s->Ipc3) {
        status=Request3(s,PJ3_START);
        if (status!=STATUS_SUCCESS) return status;
        s->Triggered=TRUE;
        if (!p->IsActive(p->Header.Context,t)) return Fault(s,STATUS_DEVICE_NOT_READY);
    }
    status=Command(s,PJ_GAIN,r->GainCeilingQ31);
    if (status!=STATUS_SUCCESS || !Live(s) || (t->Powered && !p->IsActive(p->Header.Context,t)))
        return Fault(s,status);
    return STATUS_SUCCESS;
}

static VOID Lock(SESSION *s)
{ KeWaitForSingleObject(&s->Control,Executive,KernelMode,FALSE,NULL); }
static VOID Unlock(SESSION *s) { KeReleaseMutex(&s->Control,FALSE); }

static VOID NTAPI Ref(PVOID ctx)
{ WdfObjectReference(((ENDPOINT *)ctx)->Parent->Device); }
static VOID NTAPI Deref(PVOID ctx)
{ WdfObjectDereference(((ENDPOINT *)ctx)->Parent->Device); }

static NTSTATUS Format(PVOID ctx,PUJJO_AUDIO_FORMAT *f)
{
    ENDPOINT *e=ctx;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    if (!f) return STATUS_INVALID_PARAMETER;
    Lock(e->Parent);
    if (Live(e->Parent) && e->Available) {
        f->Rate=48000;
        f->Role=(PUJJO_AUDIO_ROLE)e->Role;
        f->Channels=e->Role==PJ_ARRAY?1:2;
        f->ContainerBits=e->Role==PJ_ARRAY?16:32;
        f->ValidBits=e->Role==PJ_ARRAY?16:24;
        status=STATUS_SUCCESS;
    }
    Unlock(e->Parent);
    return status;
}
static NTSTATUS Jack(PVOID ctx,PBOOLEAN present)
{
    ENDPOINT *e=ctx;
    SESSION *s=e->Parent;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    if (!present) return STATUS_INVALID_PARAMETER;
    *present=FALSE;
    Lock(s);
    if (Live(s)) {
        if (e->Role==PJ_PHONES || e->Role==PJ_HEADSET)
            status=s->Owner.Jack(s->Token,e->Role,present);
        else { *present=TRUE; status=STATUS_SUCCESS; }
    }
    Unlock(s);
    return status;
}
static NTSTATUS NoDma(PVOID ctx,ULONG requested,PUJJO_AUDIO_BUFFER *b)
{
    UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(requested);
    UNREFERENCED_PARAMETER(b);
    return STATUS_NOT_SUPPORTED;
}
static NTSTATUS Plan(PVOID ctx,ULONG requested,PULONG actual)
{
    ULONG frames;
    return pj_plan_pcm(((ENDPOINT *)ctx)->Role,requested,actual,&frames)?
        STATUS_SUCCESS:STATUS_INVALID_BUFFER_SIZE;
}
static NTSTATUS Attach(PVOID ctx,ULONG requested,PVOID ring,ULONG bytes,PVOID *handle)
{
    ENDPOINT *e=ctx;
    SESSION *s=e->Parent;
    ULONG actual,frames;
    STREAM *t;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    if (!handle || !ring || !pj_plan_pcm(e->Role,requested,&actual,&frames) ||
        bytes!=actual) return STATUS_INVALID_PARAMETER;
    *handle=NULL;
    Lock(s);
    if (s->Stream) status=STATUS_DEVICE_BUSY;
    else if (e->Available && Live(s)) {
        t=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*t),TAG);
        if (!t) status=STATUS_INSUFFICIENT_RESOURCES;
        else {
            t->Endpoint=e; t->Ring=ring; t->Bytes=bytes; t->Frames=frames;
            t->Capture=e->Role==PJ_ARRAY || e->Role==PJ_HEADSET;
            KeInitializeSpinLock(&t->Lock);
            *handle=s->Stream=t;
            status=STATUS_SUCCESS;
        }
    }
    Unlock(s);
    return status;
}
static VOID Free(PVOID ctx,PVOID stream)
{
    ENDPOINT *e=ctx;
    SESSION *s=e->Parent;
    STREAM *t=stream;
    Lock(s);
    if (t && s->Stream==t && t->Endpoint==e) {
        Stop(s,t);
        s->Stream=NULL;
        ExFreePoolWithTag(t,TAG);
    }
    Unlock(s);
}

/* KSSTATE_STOP, ACQUIRE, PAUSE and RUN have values 0..3. PAUSE retains
 * the cursor but tears down the graph. The SOF session survives until Dx. */
static NTSTATUS SetState(PVOID ctx,PVOID stream,ULONG state)
{
    ENDPOINT *e=ctx;
    SESSION *s=e->Parent;
    STREAM *t=stream;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    KIRQL irql;
    if (state>3) return STATUS_INVALID_PARAMETER;
    Lock(s);
    if (t && t==s->Stream && t->Endpoint==e && s->Online) {
        if (state!=3) {
            status=Stop(s,t);
            KeAcquireSpinLock(&t->Lock,&irql);
            if (!state) t->Completed=t->Read=t->Position=0;
            t->Origin=t->Filled=t->Completed;
            KeReleaseSpinLock(&t->Lock,irql);
            t->State=state;
        } else if (Live(s)) {
            status=t->State==3?STATUS_SUCCESS:Run(s,t);
            if (status==STATUS_SUCCESS) t->State=3;
            else Stop(s,t);
        }
    }
    Unlock(s);
    return status;
}
static NTSTATUS Position(PVOID ctx,PVOID stream,PULONG offset)
{
    STREAM *t=stream;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    KIRQL irql;
    if (!t || !offset || ctx!=t->Endpoint) return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&t->Lock,&irql);
    if (t->Active && !t->Endpoint->Parent->Lost && !t->Endpoint->Parent->Closing && !t->Endpoint->Parent->Fault) {
        *offset=t->Position;
        status=STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&t->Lock,irql);
    return status;
}
static NTSTATUS ReadPacket(PVOID ctx,PVOID stream,PULONG number,PULONGLONG qpc,PBOOLEAN more)
{
    STREAM *t=stream;
    NTSTATUS status=STATUS_DEVICE_NOT_READY;
    KIRQL irql;
    if (!t || !number || !qpc || !more || ctx!=t->Endpoint || !t->Capture)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&t->Lock,&irql);
    if (t->Active && !t->Endpoint->Parent->Lost && !t->Endpoint->Parent->Closing && !t->Endpoint->Parent->Fault &&
        t->Completed!=t->Read) {
        if (t->Completed-t->Read>2) t->Read=t->Completed-2;
        *number=(ULONG)t->Read;
        *qpc=t->Time[t->Read&1];
        *more=++t->Read!=t->Completed;
        status=STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&t->Lock,irql);
    return status;
}
static NTSTATUS Notify(PVOID stream,PKEVENT event,BOOLEAN add)
{
    STREAM *t=stream;
    NTSTATUS status=STATUS_INVALID_PARAMETER;
    KIRQL irql;
    if (!t || !event) return status;
    KeAcquireSpinLock(&t->Lock,&irql);
    if (add?!t->Event:t->Event==event) {
        t->Event=add?event:NULL;
        status=STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&t->Lock,irql);
    return status;
}

static NTSTATUS Publish(ENDPOINT *e)
{
    static PCWSTR const ids[]={L"PJPCM\\Array",L"PJPCM\\Headphones",L"PJPCM\\HeadsetMic",L"PJPCM\\Speakers"};
    DECLARE_CONST_UNICODE_STRING(instance,L"0");
    UNICODE_STRING id;
    WDFDEVICE pdo=NULL;
    WDF_QUERY_INTERFACE_CONFIG config;
    PUJJO_AUDIO_BUS bus={0};
    NTSTATUS status;
    PWDFDEVICE_INIT init=WdfPdoInitAllocate(e->Parent->Device);
    if (!init) return STATUS_INSUFFICIENT_RESOURCES;
    RtlInitUnicodeString(&id,ids[e->Role]);
    status=WdfPdoInitAssignDeviceID(init,&id);
    if (status==STATUS_SUCCESS) status=WdfPdoInitAddHardwareID(init,&id);
    if (status==STATUS_SUCCESS) status=WdfPdoInitAssignInstanceID(init,&instance);
    if (status==STATUS_SUCCESS) status=WdfDeviceCreate(&init,WDF_NO_OBJECT_ATTRIBUTES,&pdo);
    if (init) WdfDeviceInitFree(init);
    if (status!=STATUS_SUCCESS) return status;
    bus.Header.Size=sizeof(bus);
    bus.Header.Version=PUJJO_AUDIO_PACKET_VERSION;
    bus.Header.Context=e;
    bus.Header.InterfaceReference=Ref; bus.Header.InterfaceDereference=Deref;
    bus.GetFormat=Format; bus.JackPresent=Jack; bus.Allocate=NoDma;
    bus.PlanVoice=Plan; bus.AttachVoice=Attach; bus.Free=Free;
    bus.SetState=SetState; bus.Position=Position; bus.Notification=Notify;
    if (e->Role==PJ_ARRAY || e->Role==PJ_HEADSET) bus.ReadPacket=ReadPacket;
    WDF_QUERY_INTERFACE_CONFIG_INIT(&config,&bus.Header,&GUID_PUJJO_AUDIO_BUS,NULL);
    status=WdfDeviceAddQueryInterface(pdo,&config);
    if (status==STATUS_SUCCESS) status=WdfFdoAddStaticChild(e->Parent->Device,pdo);
    if (status!=STATUS_SUCCESS) WdfObjectDelete(pdo);
    return status;
}

static EVT_WDF_DEVICE_PREPARE_HARDWARE Prepare;
static EVT_WDF_DEVICE_RELEASE_HARDWARE ReleaseHardware;
static EVT_WDF_DEVICE_D0_ENTRY Enter;
static EVT_WDF_DEVICE_D0_EXIT ExitPower;
static EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT Enumerate;
static EVT_WDF_DEVICE_SURPRISE_REMOVAL Surprise;
static EVT_WDF_DRIVER_DEVICE_ADD Add;
DRIVER_INITIALIZE DriverEntry;

static NTSTATUS Prepare(WDFDEVICE device,WDFCMRESLIST raw,WDFCMRESLIST translated)
{
    SESSION *s=Session(device);
    PJ_OWNER *p=&s->Owner;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(raw); UNREFERENCED_PARAMETER(translated);
    if (s->Attempted || s->Lost || s->Referenced || !PujjoBoardIdentityMatches())
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    /* Never interpret the appearance of an interface as DMA admission. */
    if (PjControllerAdmission(NULL)!=STATUS_SUCCESS) return STATUS_DEVICE_NOT_READY;
    s->Ipc3=FALSE;
    RtlZeroMemory(&s->V3,sizeof(s->V3));
    RtlZeroMemory(p,sizeof(*p));
    status=WdfFdoQueryForInterface(device,&GUID_PUJJO_MANAGED_IPC3,
        &s->V3.Common.Header,sizeof(s->V3),3,NULL);
    if (status==STATUS_SUCCESS) {
        *p=s->V3.Common;
        s->Referenced=p->Header.Size>=sizeof(INTERFACE) && p->Header.InterfaceDereference!=NULL;
        if (!s->Referenced || p->Header.Size!=sizeof(s->V3) || p->Header.Version!=3 ||
            !p->Header.Context || !p->Header.InterfaceReference || !p->Describe || !p->Jack ||
            !p->Start || !p->Stop || !p->Release || !p->End ||
            !s->V3.Cold || !s->V3.Phones || !s->V3.ReservePhones || !s->V3.Request ||
            !s->V3.Level || p->Vendor!=0x8086 || p->Device!=0x54c8)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        s->Ipc3=TRUE;
        return STATUS_SUCCESS;
    }
    if (status!=STATUS_NOT_SUPPORTED && status!=STATUS_NOINTERFACE) return STATUS_DEVICE_CONFIGURATION_ERROR;
    status=WdfFdoQueryForInterface(device,&GUID_PUJJO_MANAGED_SOF,&p->Header,sizeof(*p),1,NULL);
    if (status!=STATUS_SUCCESS) return STATUS_DEVICE_CONFIGURATION_ERROR;
    s->Referenced=p->Header.Size>=sizeof(INTERFACE) && p->Header.InterfaceDereference!=NULL;
    if (!s->Referenced || p->Header.Size!=sizeof(*p) || p->Header.Version!=1 ||
        !p->Header.Context || !p->Header.InterfaceReference || !p->Begin || !p->Exchange ||
        !p->Describe || !p->Jack || !p->Reserve || !p->Start || !p->Stop ||
        !p->Release || !p->End || p->Vendor!=0x8086 || p->Device!=0x54c8)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return STATUS_SUCCESS;
}
static NTSTATUS CloseLocked(SESSION *s)
{
    NTSTATUS status=STATUS_SUCCESS;
    s->Online=FALSE;
    if (s->Stream) status=Stop(s,s->Stream);
    if (s->Token) {
        NTSTATUS end=s->Owner.End(s->Token);
        s->Token=NULL;
        if (end!=STATUS_SUCCESS) status=Fault(s,end);
    }
    RtlSecureZeroMemory(s->Inbox,sizeof(s->Inbox));
    return status;
}
static NTSTATUS Enter(WDFDEVICE device,WDF_POWER_DEVICE_STATE previous)
{
    SESSION *s=Session(device);
    PVOID ri=NULL,tplg=NULL;
    ULONG bytes=0;
    NTSTATUS status;
    if (previous!=WdfPowerDeviceD3Final || !s->Referenced || s->Attempted ||
        s->Closing || s->Lost || PjControllerAdmission(NULL)!=STATUS_SUCCESS)
        return STATUS_DEVICE_NOT_READY;
    s->Attempted=TRUE;
    if (s->Ipc3) {
        status=PjReadIpc3(FALSE,&ri);
        if (status!=STATUS_SUCCESS) return status;
        status=PjReadIpc3(TRUE,&tplg);
        if (status!=STATUS_SUCCESS) {
            SofFreeFirmwareBuffer(ri);
            return status;
        }
    } else status=SofLoadFirmwareFile(L"\\SystemRoot\\System32\\drivers\\intel\\sof-ipc4\\adl-n\\sof-adl-n.ri",&ri,&bytes);
    if (status!=STATUS_SUCCESS) return status;
    Lock(s);
    status=s->Ipc3?Begin3(s,ri,tplg):Begin(s,ri,bytes);
    if (status!=STATUS_SUCCESS) CloseLocked(s);
    Unlock(s);
    if (tplg) SofFreeFirmwareBuffer(tplg);
    SofFreeFirmwareBuffer(ri);
    return status;
}
static NTSTATUS Enumerate(WDFDEVICE device)
{
    SESSION *s=Session(device);
    ULONG role;
    NTSTATUS status=STATUS_SUCCESS;
    for (role=0;role<PJ_ROLES;role++) {
        if (s->Lost || s->Closing) return STATUS_NO_SUCH_DEVICE;
        if (s->Endpoints[role].Available) status=Publish(&s->Endpoints[role]);
        if (status!=STATUS_SUCCESS) break;
    }
    return status;
}
static NTSTATUS ExitPower(WDFDEVICE device,WDF_POWER_DEVICE_STATE target)
{
    SESSION *s=Session(device);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(target);
    InterlockedExchange(&s->Closing,1);
    Lock(s);
    status=CloseLocked(s);
    Unlock(s);
    return status;
}
static VOID Surprise(WDFDEVICE device)
{
    SESSION *s=Session(device);
    InterlockedExchange(&s->Lost,1);
    InterlockedExchange(&s->Closing,1);
    Lock(s);
    CloseLocked(s);
    Unlock(s);
}
static NTSTATUS ReleaseHardware(WDFDEVICE device,WDFCMRESLIST list)
{
    SESSION *s=Session(device);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(list);
    InterlockedExchange(&s->Closing,1);
    Lock(s);
    status=CloseLocked(s);
    if (s->Referenced) {
        s->Referenced=FALSE;
        s->Owner.Header.InterfaceDereference(s->Owner.Header.Context);
    }
    Unlock(s);
    return status;
}
static NTSTATUS Add(WDFDRIVER driver,PWDFDEVICE_INIT init)
{
    WDFDEVICE device;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_PNPPOWER_EVENT_CALLBACKS cb;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&cb);
    cb.EvtDevicePrepareHardware=Prepare;
    cb.EvtDeviceReleaseHardware=ReleaseHardware;
    cb.EvtDeviceSurpriseRemoval=Surprise;
    cb.EvtDeviceD0Entry=Enter;
    cb.EvtDeviceD0Exit=ExitPower;
    cb.EvtDeviceSelfManagedIoInit=Enumerate;
    WdfDeviceInitSetPnpPowerEventCallbacks(init,&cb);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,SESSION);
    status=WdfDeviceCreate(&init,&attr,&device);
    if (status==STATUS_SUCCESS) {
        Session(device)->Device=device;
        KeInitializeMutex(&Session(device)->Control,0);
    }
    return status;
}
NTSTATUS DriverEntry(PDRIVER_OBJECT driver,PUNICODE_STRING registry)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg,Add);
    return WdfDriverCreate(driver,registry,WDF_NO_OBJECT_ATTRIBUTES,&cfg,WDF_NO_HANDLE);
}
