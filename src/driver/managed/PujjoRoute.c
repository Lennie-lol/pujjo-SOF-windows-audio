/* SPDX-License-Identifier: BSD-3-Clause */
#include "PujjoRoute.h"
#include "../PujjoDmaPlan.h"
#include "../PujjoDmicProfile.h"
#include "../PujjoDmicNhltBytes.h"

static PJ_DWORD get32(const PJ_BYTE *p)
{
    return p[0] | ((PJ_DWORD)p[1]<<8) | ((PJ_DWORD)p[2]<<16) | ((PJ_DWORD)p[3]<<24);
}

int pj_load_modules(const PJ_BYTE *ri, PJ_SIZE bytes, pj_modules *m)
{
    static const PJ_BYTE copier[16]={0x83,0x0c,0xa0,0x9b,0x12,0xca,0x83,0x4a,0x94,0x3c,0x1f,0xa2,0xe8,0x2f,0x9d,0xda};
    static const PJ_BYTE gain[16]={0xa8,0xa9,0xbc,0x61,0xd0,0x18,0x18,0x4a,0x8e,0x7b,0x26,0x39,0x21,0x98,0x04,0xb7};
    return ri && m && pj_firmware_load_profile(ri,bytes,copier,&m->copier)==PJ_CATALOG_OK &&
        pj_firmware_load_profile(ri,bytes,gain,&m->gain)==PJ_CATALOG_OK &&
        m->copier.module.module_id==4 && m->gain.module.module_id==6;
}

/* Compare every field of the independent recovery-derived v1.5 proposal.
 * A match is necessary but never qualifies the board or the clocks. */
static int geometry(PJ_DWORD role, const PJ_BYTE *blob, PJ_DWORD bytes)
{
    pj_dmic_profile info;
    PJ_DWORD i, speaker=role==PJ_SPEAKER;
    const PJ_DWORD ssp[24]={
        0,0xee000105u,96,0xffffff10u,0xffffff10u,0xffffff10u,0xffffff10u,
        0xffffff10u,0xffffff10u,0xffffff10u,0xffffff10u,
        speaker?0xc1d00777u:0xc1d00f77u,0xd0700000u,0,
        speaker?0x0a200000u:0x02990000u,3,3,0x4002,0,0x07070000u,0x20,
        speaker?0x100001u:1u,1,0
    };
    if (!blob || role>=PJ_ROLES) return 0;
    if (role==PJ_ARRAY) {
        if (bytes!=1848 || !pj_dmic_validate(blob,bytes,&info)) return 0;
        for (i=0;i<bytes;i++)
            if (blob[i]!=PujjoDmicNhlt[sizeof(PujjoDmicNhlt)-1848+i]) return 0;
        return 1;
    }
    if (bytes!=sizeof(ssp)) return 0;
    for (i=0;i<24;i++) if (get32(blob+i*4)!=ssp[i]) return 0;
    return 1;
}

/* Base module config and input format, Intel IPC4, in DWORDs. */
static void base(PJ_DWORD *p,const pj_firmware_config *cfg,int array)
{
    /* Preserve zero CPC (firmware maximum clock). Do not invent timing data. */
    p[0]=cfg->cpc; p[1]=cfg->ibs; p[2]=cfg->obs;
    p[3]=(cfg->instance_bytes+4095u)/4096u;
    p[4]=48000; p[5]=32; p[6]=array?0xffff3210u:0xffffff10u;
    p[7]=array?5u:1u; p[8]=0; p[9]=array?0x12004u:0x11802u;
}
static PJ_DWORD copier(PJ_DWORD *p,const pj_firmware_config *cfg,int array,
                      PJ_DWORD node,const PJ_BYTE *blob,PJ_DWORD bytes)
{
    PJ_DWORD i;
    base(p,cfg,array);
    for (i=0;i<6;i++) p[10+i]=p[4+i];
    p[16]=0; p[17]=node; p[18]=4*cfg->ibs;
    p[19]=blob?bytes/4:1;
    for (i=0;i<p[19];i++) p[20+i]=blob?get32(blob+i*4):0;
    return 80+p[19]*4;
}
int pj_route_build(pj_route *r,const pj_modules *m,const pj_ids *id,
                   PJ_DWORD role,const PJ_BYTE *blob,PJ_DWORD bytes)
{
    PJ_DWORD cp,gp,host,dai,n=role==PJ_ARRAY?768u:384u;
    int capture=role==PJ_HEADSET || role==PJ_ARRAY;
    pj_firmware_config c,g;
    if (!r) return 0;
    r->pages=0;
    if (!m || !id || !geometry(role,blob,bytes) || id->pipeline>255 ||
        !id->host_tag || id->host_tag>15 || id->copier_a==id->copier_b ||
        id->copier_a>=m->copier.module.instance_max_count ||
        id->copier_b>=m->copier.module.instance_max_count ||
        id->gain>=m->gain.module.instance_max_count ||
        id->copier_a>255 || id->copier_b>255 || id->gain>255 ||
        pj_firmware_plan_ll(&m->copier,n,n,&c,&cp)!=PJ_CATALOG_OK ||
        pj_firmware_plan_ll(&m->gain,n,n,&g,&gp)!=PJ_CATALOG_OK ||
        cp*2+gp>20) return 0;
    host=(capture?0x100u:0u)|(id->host_tag-1);
    dai=role==PJ_ARRAY?0xb00u:role==PJ_HEADSET?0xd00u:role==PJ_SPEAKER?0xc10u:0xc00u;
    r->source_bytes=copier(r->source,&c,role==PJ_ARRAY,capture?dai:host,capture?blob:0,bytes);
    r->sink_bytes=copier(r->sink,&c,role==PJ_ARRAY,capture?host:dai,capture?0:blob,bytes);
    base(r->level,&g,role==PJ_ARRAY);
    r->level[10]=0xffffffffu;
    r->level[11]=r->level[12]=r->level[13]=r->level[14]=r->level[15]=0;
    r->copier=m->copier.module.module_id; r->gain=m->gain.module.module_id;
    r->ids=*id; r->role=role; r->pages=cp*2+gp;
    return 1;
}

int pj_command(pj_route *r,enum pj_edge op,PJ_DWORD value,pj_ipc4_packet *p)
{
    pj_ids *id;
    if (!r || !r->pages || !p || (op!=PJ_GAIN && value)) return 0;
    id=&r->ids;
    switch (op) {
    case PJ_CREATE: return !pj_ipc4_pipeline_create(id->pipeline,0,r->pages,0,0,p);
    case PJ_SOURCE: return !pj_ipc4_module_init(r->copier,id->copier_a,id->pipeline,0,0,
                        (const PJ_BYTE *)r->source,r->source_bytes,p);
    case PJ_LEVEL: return !pj_ipc4_module_init(r->gain,id->gain,id->pipeline,0,0,
                        (const PJ_BYTE *)r->level,sizeof(r->level),p);
    case PJ_SINK: return !pj_ipc4_module_init(r->copier,id->copier_b,id->pipeline,0,0,
                        (const PJ_BYTE *)r->sink,r->sink_bytes,p);
    case PJ_BIND_IN: return !pj_ipc4_module_link(1,r->copier,id->copier_a,0,r->gain,id->gain,0,p);
    case PJ_BIND_OUT: return !pj_ipc4_module_link(1,r->gain,id->gain,0,r->copier,id->copier_b,0,p);
    case PJ_PAUSE: case PJ_RUN: case PJ_RESET:
        return !pj_ipc4_pipeline_state(id->pipeline,op==PJ_RUN?4u:op==PJ_PAUSE?3u:2u,p);
    case PJ_DELETE: return !pj_ipc4_pipeline_delete(id->pipeline,p);
    case PJ_GAIN:
        if (value>0x7fffffffu) return 0;
        r->volume[0]=0xffffffffu; r->volume[1]=value;
        r->volume[2]=r->volume[3]=r->volume[4]=r->volume[5]=0;
        return !pj_ipc4_large_config_set(r->gain,id->gain,0,
                   (const PJ_BYTE *)r->volume,sizeof(r->volume),p);
    default: return 0;
    }
}

int pj_plan_pcm(PJ_DWORD role,PJ_DWORD requested,PJ_DWORD *bytes,PJ_DWORD *frames)
{
    PJ_DWORD ms,total;
    if (!bytes || !frames || role>=PJ_ROLES || !requested) return 0;
    if (role==PJ_ARRAY) {
        if (!pj_dmic_voice_ring(requested,&total,&ms)) return 0;
        total/=8;
    } else {
        /* Two halves, each an integral number of 1 ms firmware chunks. */
        if (!pj_pcm_notification_ring(48000,2,32,24,requested,&total,&ms) || ms>50) return 0;
    }
    *frames=ms*48; *bytes=total;
    return 1;
}
int pj_period(PJ_DWORD role,PJ_DWORD frames,PJ_BYTE *client,PJ_DWORD cb,
              PJ_BYTE *wire,PJ_DWORD wb)
{
    PJ_DWORD i;
    if (!client || !wire || role>=PJ_ROLES || !frames || frames>2400 || frames%48 ||
        wb!=frames*(role==PJ_ARRAY?16u:8u) || cb!=frames*(role==PJ_ARRAY?2u:8u)) return 0;
    if (role==PJ_ARRAY) {
        /* Sum as offset binary. Removing the bias after averaging avoids
         * signed overflow at both full-scale extremes. */
        for (i=0;i<frames;i++,wire+=16,client+=2) {
            unsigned long long sum=0;
            PJ_DWORD j,v;
            for (j=0;j<4;j++) sum+=get32(wire+4*j)^0x80000000u;
            v=(PJ_DWORD)(sum>>18)^0x8000u;
            client[0]=(PJ_BYTE)v; client[1]=(PJ_BYTE)(v>>8);
        }
    } else for (i=0;i<frames*2;i++,wire+=4,client+=4) {
        /* Windows valid bits are left aligned. IPC4 S24_4LE is right aligned. */
        if (role==PJ_HEADSET) {
            client[0]=0; client[1]=wire[0]; client[2]=wire[1]; client[3]=wire[2];
        } else {
            wire[0]=client[1]; wire[1]=client[2]; wire[2]=client[3];
            wire[3]=(wire[2]&128u)?255:0;
        }
    }
    return 1;
}
