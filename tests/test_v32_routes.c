/* SPDX-License-Identifier: BSD-3-Clause */
/* Test the CPU data path and encoded commands. No DSP or reply doubles. */
#include "managed/PujjoRoute.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static PJ_BYTE ri[707036], ssp0[96], ssp1[96], dmic[1848];
static pj_modules m;
static pj_route r;
static void load(const char *file,PJ_BYTE *buf,size_t n)
{
    FILE *f=fopen(file,"rb");
    assert(f && fread(buf,1,n,f)==n && fgetc(f)==EOF);
    fclose(f);
}
static void graph(PJ_DWORD role,PJ_BYTE *blob,PJ_DWORD len,PJ_DWORD from,PJ_DWORD to)
{
    pj_ids ids={1,3,7,9,2};
    pj_ipc4_packet q;
    unsigned i;
    assert(pj_route_build(&r,&m,&ids,role,blob,len));
    assert(r.source[17]==from && r.sink[17]==to);
    assert(r.source_bytes+r.sink_bytes==164+len);
    assert(r.copier==4 && r.gain==6 && r.pages && r.pages<=20);
    assert(r.level[10]==0xffffffffu && r.level[11]==0);
    assert(r.source[1]==(role==PJ_ARRAY?768u:384u));
    assert(!memcmp((role==PJ_ARRAY || role==PJ_HEADSET?r.source:r.sink)+20,blob,len));
    for (i=0;i<=PJ_GAIN;i++) {
        assert(pj_command(&r,(enum pj_edge)i,0,&q) && !pj_ipc4_validate(&q));
        if (i==PJ_SOURCE) assert(q.primary==0x40070004 && q.payload_bytes==r.source_bytes);
        if (i==PJ_BIND_IN) assert(q.primary==0x45070004 && q.extension==0x20006);
        if (i==PJ_BIND_OUT) assert(q.primary==0x45020006 && q.extension==0x90004);
        if (i==PJ_GAIN) assert(q.primary==0x44020006 && q.payload_bytes==24 && !r.volume[1]);
    }
    assert(!pj_command(&r,PJ_GAIN,0x80000000u,&q));
    printf("role=%u source=0x%x sink=0x%x pages=%u copier_cpc=%u gain_cpc=%u\n",
           role,from,to,r.pages,r.source[0],r.level[0]);
    for (i=0;i<len;i++) {
        blob[i]^=1;
        assert(!pj_route_build(&r,&m,&ids,role,blob,len) && !pj_command(&r,PJ_CREATE,0,&q));
        blob[i]^=1;
    }
    assert(!pj_route_build(&r,&m,&ids,role,blob,len-1));
    ids.copier_b=ids.copier_a;
    assert(!pj_route_build(&r,&m,&ids,role,blob,len));
    ids.copier_b=2;ids.host_tag=0;
    assert(!pj_route_build(&r,&m,&ids,role,blob,len));
}
int main(int argc,char **argv)
{
    PJ_BYTE client[384]={0},wire[768]={0},back[384]={0};
    PJ_DWORD bytes,frames,i;
    assert(pj_plan_pcm(PJ_PHONES,3840,&bytes,&frames) && bytes==3840 && frames==240);
    assert(pj_plan_pcm(PJ_ARRAY,1,&bytes,&frames) && bytes==3840 && frames==960);
    assert(!pj_plan_pcm(PJ_ROLES,3840,&bytes,&frames) &&
           !pj_plan_pcm(PJ_SPEAKER,38401,&bytes,&frames));
    for (i=0;i<384;i++) client[i]=(PJ_BYTE)(i%4?i:0);
    client[3]=0x80; client[7]=0x7f;
    assert(pj_period(PJ_PHONES,48,client,384,wire,384) && wire[3]==255 && !wire[7]);
    assert(pj_period(PJ_HEADSET,48,back,384,wire,384) && !memcmp(back,client,384));
    assert(!pj_period(PJ_SPEAKER,48,client,383,wire,384));
    assert(!pj_period(PJ_ARRAY,48,client,96,wire,767));
    assert(!pj_period(PJ_HEADSET,0xffffffffu,client,384,wire,384));
    for (i=0;i<768;i+=4) {
        wire[i]=wire[i+1]=wire[i+2]=i<16?0:255;
        wire[i+3]=i<16?128:127;
    }
    assert(pj_period(PJ_ARRAY,48,client,96,wire,768));
    assert(client[0]==0 && client[1]==128 && client[2]==255 && client[3]==127);
    puts("PASS: period planning, PCM extremes, stereo round trip and invalid spans");
    if (argc==1) return 0;
    assert(argc==5);
    load(argv[1],ri,sizeof(ri));load(argv[2],ssp0,96);load(argv[3],ssp1,96);load(argv[4],dmic,1848);
    assert(pj_load_modules(ri,sizeof(ri),&m));
    graph(PJ_PHONES,ssp0,96,2,0xc00);
    graph(PJ_SPEAKER,ssp1,96,2,0xc10);
    graph(PJ_HEADSET,ssp0,96,0xd00,0x102);
    graph(PJ_ARRAY,dmic,1848,0xb00,0x102);
    puts("PASS: four manifest-backed IPC4 graphs, command fields, invalid IDs and 2136 single-byte mutations");
    return 0;
}
