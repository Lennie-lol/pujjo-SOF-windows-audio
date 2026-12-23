/* SPDX-License-Identifier: BSD-3-Clause */
/* Compile against a Linux v6.12 include tree with -I<linux>/include.
 * The two aliases below supply kernel types for a userspace ABI check. */
#include <stdint.h>
#include <string.h>
#include <assert.h>
typedef uint32_t u32;
#define __packed __attribute__((packed))
#define BIT(n) (1u << (n))
#include <sound/sof/dai.h>
#include <sound/sof/stream.h>
#include "../src/driver/managed/PujjoIpc3.h"

int main(void)
{
    struct sof_ipc_pcm_params pcm = {0};
    struct sof_ipc_dai_config dai = {0};
    pj3_request q;
    pj3_dai link;
    _Static_assert(sizeof(q)==sizeof(pcm), "PCM layout");
    _Static_assert(sizeof(link)==sizeof(dai), "DAI layout");
    _Static_assert(sizeof(struct sof_ipc_stream_posn)==76, "position layout");

    pcm.hdr.size=sizeof(pcm);
    pcm.hdr.cmd=SOF_IPC_GLB_STREAM_MSG | SOF_IPC_STREAM_PCM_PARAMS;
    pcm.comp_id=42;
    pcm.params.hdr.size=sizeof(pcm.params);
    pcm.params.buffer.pages=16;
    pcm.params.buffer.size=65536;
    pcm.params.frame_fmt=SOF_IPC_FRAME_S24_4LE;
    pcm.params.rate=48000;
    pcm.params.stream_tag=3;
    pcm.params.channels=2;
    pcm.params.sample_valid_bytes=3;
    pcm.params.sample_container_bytes=4;
    pcm.params.host_period_bytes=4096;
    pcm.params.no_stream_position=1;
    assert(pj3_encode(&q,PJ3_PARAMS,42,3));
    assert(!memcmp(&q,&pcm,sizeof(q)));

    dai.hdr.size=sizeof(dai);
    dai.hdr.cmd=SOF_IPC_GLB_DAI_MSG | SOF_IPC_DAI_CONFIG;
    dai.type=SOF_DAI_INTEL_SSP;
    dai.format=SOF_DAI_FMT_CBC_CFC | SOF_DAI_FMT_I2S;
    dai.ssp.mclk_rate=19200000;
    dai.ssp.fsync_rate=48000;
    dai.ssp.bclk_rate=2400000;
    dai.ssp.tdm_slots=2;
    dai.ssp.rx_slots=dai.ssp.tx_slots=3;
    dai.ssp.sample_valid_bits=24;
    dai.ssp.tdm_slot_width=25;
    dai.ssp.mclk_direction=1;
    dai.ssp.clks_control=SOF_DAI_INTEL_SSP_CLKCTRL_BCLK_ES;
    pj3_ssp0(&link);
    assert(!memcmp(&link,&dai,sizeof(link)));
    return 0;
}
