# V29: parent-provider DMA contract, offline only

## Physical V28 evidence (2026-12-12)

User-reported test on Pujjo rev3, with CoolStar HDA Bus 1.0.6.0 and discovery source [9dd5b07](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/commit/9dd5b07258ed10bae31be251e9057324a72b9ee9), signed artifact [16632593429](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/actions/runs/49011974263/artifacts/16632593429). Install and Verify returned the same report:

```text
schema=1;state=complete;query=0x00000000;version=1;size=144;controller=0x54C8;methods=0x3F;resourcesQueried=1;resources=0x00000000;hdaBytes=16384;dspBytes=1048576;ppContained=1;ipc4DspSpan=1;bootAuthorized=0
Parent and HDMI codec bindings match the baseline. Verify playback manually.
```

Discovery verified ABI and reported BAR geometry, not MMIO operation, DMA, stream use, IRQ, DSP power or firmware boot. The six method groups were present, not exercised. HDMI was working before the experiment and the user confirmed audible playback after rollback. Audible playback during the bound discovery interval was not explicitly reported; do not infer it from unchanged bindings.

Rollback uninstalled and deleted the package. Its final assertion expecting problem code 28 failed. After a targeted rescan and a Windows restart the present ADSP child had no driver or service reported, PnPUtil showed Stopped, and the user reported:

| Property | Value |
|---|---|
| ConfigFlags | 0 |
| InstallState | 0 |
| DevNodeStatus | 25174016 (0x01802000) |
| ProblemCode | 0 |
| HasProblem | False |

A query for the discovery package, a query for its system driver, and the subject-specific certificate checks in LocalMachine Root and TrustedPublisher returned no entries. The baseline parent/HDMI binding checks passed before the original rollback's final assertion. This is verified package/trust cleanup with a PnP state discrepancy, not an exact rollback pass. It is consistent with a null/unbound device state ([Microsoft documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/installing-a-null-driver)); the exact Windows installation mechanism is unverified. Keep the original DUT rollback journal. No further removal, rescan or reboot is necessary solely to force code 28.

The draft rollback change checks driver/service absence and non-started state rather than treating problem code zero alone as success. It archives the observed discrepancy separately and does not change Install.ps1's Code 28 gate. It has not been tested on Windows or packaged; it is not authorization for a repeat DUT test.

## Pinned parent audit

Source baseline: [CoolStar 1.0.6 tag commit 76dbc244](https://github.com/coolstar/sklhdaudbus/tree/76dbc244c36645796df03c53ddc6122e059e2d62). The actual installed binary's v1 ABI was confirmed above; its source equivalence beyond that is not proven.

| Resource or path | Upstream finding | Required direction |
|---|---|---|
| BDL | [hdac_stream_setup](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/hdac_stream.cpp) programs MmGetPhysicalAddress; ADSPPrepareDSP exposes the CPU pointer after setup. | Parent allocates requester-mapped BDL and payload, populates/validates descriptors before any address publication. No raw address fallback. |
| Shared DMA | [PrepareHardware](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/fdo.cpp#L376-L433) allocates position, ring and BDL memory; [controller code](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/hdac_controller.cpp#L105-L190) programs raw physical CORB, RIRB and position addresses. | Parent owns those controller-global resources. Audit all requester mappings, not just SOF firmware pages; child must never alter global rings or position bases. Any remapping policy must cover existing HDMI paths. |
| Stream | [adsp.cpp](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/adsp.cpp#L92-L312) allocates from shared streams, uses a raw pointer handle and releases its lock before preparation. | Opaque generation-bound exclusive lease, validate under lifecycle serialization; no stream reuse before retirement. Preserve HDMI stream allocation and reject unavailable target stream rather than steal it. |
| Interrupt | [ADSP registration](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/adsp.cpp#L62-L88) updates callback/context separately; [parent ISR](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/hdac_controller.cpp#L374-L474) reads them. | Publish/unpublish pair under parent interrupt synchronization, drain ISR and any deferred work before child context release. Do not wait while holding the ISR lock. |
| Stop/removal | Stop/reset helpers have no returned retirement proof. [ReleaseHardware](https://github.com/coolstar/sklhdaudbus/blob/76dbc244c36645796df03c53ddc6122e059e2d62/sklhdaudbus/fdo.cpp#L484-L676) frees shared DMA and unmaps BARs. | Revoke leases before teardown, prohibit BAR access after loss, keep requester mapping and backing valid until an accountable platform provider confirms retirement/containment. |

## Proposed separate provider ABI (design, not implemented)

Use a new GUID or explicitly negotiated v2 interface; keep existing v1 discovery intact. Do not infer proof from the v1 methods or use v1 fallback for boot. Provider owns the PCI requester and is the sole publisher of DMA addresses.

1. Acquire exclusive parent-managed lease, with parent resource epoch, requester identity, stream index, lease and mapping generation. Reject stale tokens and unavailable stream; retain parent lifetime according to a documented PnP contract.
2. Stage private, requester-correct BDL and payload mappings through the parent DMA adapter. Windows [common buffer logical addresses](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfcommonbuffer/nf-wdfcommonbuffer-wdfcommonbuffercreate) are a candidate for mapping, not proof of retirement. Enforce address width, alignment, descriptor bounds, direction and controller requirements. No publication until all prerequisites pass.
3. Publish only through the owner; mark exposure before the first descriptor address can reach hardware, even if RUN is never set. No controller-wide reset for the child.
4. Serialize stop/revoke against start and callbacks. Prohibit new publication after revocation. A stop acknowledgement or reset is local evidence only. IRQ rundown and removal of callback references are separately required.
5. The platform/bus owner must prove no new requests plus completion/containment of accepted reads and posted writes for the same requester and mapping generation. Original logical addresses and backing must stay owned until the legal unmap/free boundary, including failed start, timeout, rebalance, D0 exit and surprise removal when BAR access is unavailable. Neither a TLB flush nor a software timeout proves this. See [V27 retirement analysis](PUJJO_SIMPLIFIED_DMA_RETIREMENT.md) and [FlushDomain](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_flush_domain).
6. Release only after the above conditions. Unpublished failure can release only truly private child mappings after callback rundown; parent shared mappings have their own lifetime. Retaining pages alone is not a guarantee of IOVA ownership across PnP loss.

The executable specification in tests/test_v29_adsp_contract.py models these sequencing rules with synthetic evidence; it is not an implemented provider and cannot authorize boot. In particular it tests stale identities, incomplete proof, publication before RUN, sticky BAR loss, and duplicate release.

## Admission status and next work

No safe retirement provider identified; **both physical firmware gates remain closed**. No kernel changes, new signed package, DMA operation, or firmware boot is proposed in this change. Preserve the installed CoolStar binary. A separate parent fork (with upstream license retained) would first need an offline resource ownership and callback rundown review, then a verified documented platform containment/retirement contract. Only after that can requester-correct mappings and a new ABI be implemented and the V27 IPC4 parser, ICCMAX and FW_READY logic integrated, with HDMI regression tests and separately authorized physical trials. A fork alone cannot manufacture the platform guarantee.

Validation: the standalone Python contract tests are hardware-free. PowerShell classification fixtures are intended for a Windows/PowerShell runner; no DUT action is performed by that test. Full Windows CI, actual rollback script behavior and parent implementation remain outstanding.
