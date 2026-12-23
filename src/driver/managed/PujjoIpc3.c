/* SPDX-License-Identifier: BSD-3-Clause */
/* SOF 2.2 Intel cAVS IPC3 only. All untrusted fields are little endian.
 * Strict layout for the separately SHA-256 pinned community build. */
#include "PujjoIpc3.h"

static PJ_DWORD le(const PJ_BYTE *p)
{
    return p[0] | ((PJ_DWORD)p[1]<<8) | ((PJ_DWORD)p[2]<<16) | ((PJ_DWORD)p[3]<<24);
}

static int version(const PJ_BYTE *p)
{
    /* Reproducible build counter 0xffff, ASCII tag 57864, ABI 3.22.1. */
    return le(p)==60 && le(p+4)==0x20002 && le(p+8)==0xffff0000u &&
        le(p+34)==0x36383735 && p[38]=='4' && !p[39] &&
        le(p+40)==0x03016001 && le(p+44)==0x0f80a51b;
}

int pj3_image(const PJ_BYTE *ri,PJ_DWORD bytes)
{
    /* XMan type 1, seven active entries in a fixed 16-entry table.
     * Each row is region, SRAM window, length, relative offset. */
    static const PJ_DWORD layout[][4]={
        {5,0,4096,0},{1,0,4096,4096},{0,1,8192,0},{3,2,2048,0},
        {6,2,2048,2048},{4,2,4096,4096},{2,3,8192,0}
    };
    PJ_DWORD i;
    if (!ri || bytes!=PJ3_IMAGE || le(ri)!=0x6e614d58 || le(ri+4)!=PJ3_PREFIX ||
        le(ri+8)!=16 || le(ri+12)!=0x01000000 || le(ri+16)!=1 ||
        le(ri+20)!=416 || le(ri+24)!=400 || le(ri+28)!=0x70000000 ||
        le(ri+32)!=1 || le(ri+36)!=7 || le(ri+0x1d0)!=0 ||
        le(ri+0x1d4)!=80 || !version(ri+0x1d8) ||
        le(ri+PJ3_PREFIX)!=0x44504324) return 0;
    for (i=0;i<7;i++) {
        const PJ_BYTE *e=ri+40+24*i;
        if (le(e+4)!=layout[i][0] || le(e+8)!=layout[i][1] ||
            le(e+16)!=layout[i][2] || le(e+20)!=layout[i][3]) return 0;
    }
    return 1;
}

int pj3_ready(const PJ_BYTE *p,PJ_DWORD bytes)
{
    return p && bytes==PJ3_READY && le(p)==bytes && le(p+4)==0x70000000 &&
        !le(p+8) && !le(p+12) && !le(p+16) && !le(p+20) && version(p+24) &&
        le(p+84)==16 && !le(p+88);
}

/* x64 LE. The qualified owner must supply the actual PCM1P component ID
 * and reserve a 64 KiB HDA ring. No host page table is passed to the DSP. */
int pj3_encode(pj3_request *q,PJ_DWORD cmd,PJ_DWORD component,PJ_DWORD tag)
{
    PJ_DWORD i;
    if (!q || component==0xffffffffu || !tag || tag>15 ||
        (cmd!=PJ3_PARAMS && cmd!=PJ3_START && cmd!=PJ3_STOP && cmd!=PJ3_FREE)) return 0;
    for (i=0;i<27;i++) q->word[i]=0;
    q->word[0]=cmd==PJ3_PARAMS?108u:12u;
    q->word[1]=cmd;
    q->word[2]=component;
    if (cmd==PJ3_PARAMS) {
        q->word[6]=84; /* sizeof sof_ipc_stream_params */
        q->word[9]=16;
        q->word[10]=65536;
        q->word[15]=1; /* S24_4LE, playback, interleaved */
        q->word[17]=48000;
        q->word[18]=(2u<<16)|tag;
        q->word[19]=(4u<<16)|3;
        q->word[20]=4096;
        q->word[21]=1; /* HDA owner reports periods */
    }
    return 1;
}

int pj3_reply(const pj3_request *q,const PJ_BYTE *p,PJ_DWORD bytes)
{
    if (!q || !p || bytes!=(q->word[1]==PJ3_PARAMS?20u:12u) ||
        le(p)!=bytes || le(p+8)) return 0;
    if (bytes==12) return le(p+4)==0x10000000;
    return le(p+4)==PJ3_PARAMS && le(p+12)==q->word[2] &&
        le(p+16)%76==0 && le(p+16)<=4096-76;
}

/* sof_link_ssp_load and sof_dai_set_format for this pinned topology.
 * Initial setup only. The owner must coordinate subsequent stage flags
 * with the widget lifetime and reject machines requiring MCLK overrides. */
void pj3_ssp0(pj3_dai *config)
{
    PJ_DWORD i;
    PJ_DWORD *ssp=config->word+13;
    for (i=0;i<54;i++) config->word[i]=0;
    config->word[0]=sizeof(*config);
    config->word[1]=0x80010000u; /* DAI_CONFIG */
    config->word[2]=1; /* Intel SSP, index 0 */
    config->word[4]=0x4001; /* I2S, codec consumes BCLK and frame sync */
    ssp[2]=19200000;
    ssp[3]=48000;
    ssp[4]=2400000;
    ssp[5]=2;
    ssp[6]=3;
    ssp[7]=3;
    ssp[8]=24;
    ssp[9]=25;
    ssp[10]=1; /* MCLK direction */
    ssp[12]=0x80; /* BCLK early start */
}
