# Pujjo CoolStar ADSP child discovery

On Pujjo, CoolStar HDA Bus 1.0.6.0 was reported working with HDMI and enumerating `CSAUDIO\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8` with Code 28. That establishes enumeration and HDMI operation on the same controller. The publicly audited bus source reports INF version 1.0.0.0, so its ABI and behavior must be checked against the installed package before depending on them.

## Source and ownership

| Area | Audited public implementation | Consequence for Pujjo |
|---|---|---|
| Binding and ABI | [CoolStar PDO creation and interface registration](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/buspdo.cpp#L184-L218) and [v1 declaration](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.h) publish a separate ADSP PDO and GUID `752A2CAE-3455-4D18-A184-8B34B22632CE`. The x64 structure has a 32-byte standard header, controller ID at 32, first method at 40 and total size 144. | Match the exact child ID. Query v1 while starting the child and check the returned header and controller before querying metadata. |
| Resources and D0 | [GetResources and SetPowerState](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.cpp#L5-L60) return borrowed BAR/PPCAP pointers. The power method adds or removes a parent idle hold. [The interface reference callbacks are no-ops](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.cpp#L369-L397). | A successful query does not pin the BAR mappings through D0 changes or rebalance. Access needs a parent-defined resource lifetime with revocation and callback synchronization. |
| HDMI and stream ownership | [ADSP stream selection and release](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.cpp#L92-L228) and [HDA stream selection](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/hdaudio.cpp#L178-L270) use the shared stream array and controller interrupt lock. Holding a stream also holds the parent awake. | The parent must arbitrate stream leases. The PCI loader's whole-controller reset and empty CORB/RIRB/position-base checks are incompatible with an operating HDMI codec. |
| DMA | [PrepareDSP, CleanupDSP and TriggerDSP](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.cpp#L231-L312) set up the parent BDL and give the child its CPU pointer. The bus derives the BDL bus address with `MmGetPhysicalAddress`. The public ABI has no payload mapping or DMA-adapter transfer. Trigger is void. There is no paired acknowledgement that fetched descriptors and accepted transactions are retired before backing is released. | The ABI can reserve a shared HDA stream but cannot establish requester-correct mappings or the required retirement guarantee. Publishing physical payload addresses is unsupported. |
| Interrupts and removal | [Registration](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/adsp.cpp#L62-L88) sets one callback/context pair, and [the parent ISR](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/hdac_controller.cpp#L374-L474) services ADSP along with controller events. [Parent release and D0 transitions](https://github.com/coolstar/sklhdaudbus/blob/5477b93a3b68c474819abf2094a49d0e2d8d9799/sklhdaudbus/fdo.cpp#L484-L676) own controller reset, unmapping and frees. | The interface exposes no generation token, synchronized IRQ unregister/drain, or mapping-retention guarantee covering failure, stop, rebalance and unsafe BAR access after disappearance. |

The working [Chromebook SOF Audio child](https://github.com/ferrellsl/Chromebook-SOF-Audio/blob/5ac7bac40cd1a39718c8be7e46023e9161573f1d/drivers/cbsof/cbsof/sofdevice.cpp#L145-L240) queries this GUID, takes a parent D0 hold and refreshes the borrowed BARs. Its [Gemini Lake IPC3 loader](https://github.com/ferrellsl/Chromebook-SOF-Audio/blob/5ac7bac40cd1a39718c8be7e46023e9161573f1d/drivers/cbsof/cbsof/dsp.cpp#L327-L456) programs a reserved stream with physical-address payload descriptors. The Dell trace and playback/recording verify a successful operating path. They do not prove revocation after surprise removal or safe DMA retirement on Pujjo.

The [missingtools Tiger Lake path](https://github.com/missingtools-dev/chromebook-windows-audio-driver/blob/bf32ac80c2e015ea4c4a5d2540a40d1b83131f0c/src/dsp/hda_stream.cpp#L171-L227) uses a standalone controller path and physical addresses. [Linux SOF's Tiger Lake operations](https://github.com/torvalds/linux/blob/master/sound/soc/sof/intel/tgl.c) and [HDA firmware loader](https://github.com/torvalds/linux/blob/master/sound/soc/sof/intel/hda-loader.c) show the applicable ICCMAX setup, ROM handshake and code-loader transfer. Linux owns and maps the controller's DMA resources under its own kernel contracts.

## Implemented child

The separate KMDF project and INF have one hardware model and no audio endpoints or filters. The driver requires the exact child hardware ID plus the existing SMBIOS Pujjo rev3 guard. It uses [WdfFdoQueryForInterface](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdffdo/nf-wdffdo-wdffdoqueryforinterface) during PrepareHardware. It verifies successful return, version, size, controller and header callbacks before making one synchronous `GetResources` call with the optional PCI and NHLT arguments null. It balances the interface reference in the same callback. The pointers are used as numeric values for a range check and are never dereferenced or persisted. The result is a device-local registry string. No loader, DMA, registry boot authorization, power hold, interrupt registration, MMIO or PCI programming is linked into this child. CI provides unsigned review files.

After a signed, separately authorized discovery run, the following commands read the child identity and result without changing device state:

```powershell
$children = Get-PnpDevice -PresentOnly | Where-Object {
    $_.InstanceId -like 'CSAUDIO\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8\*'
}
foreach ($child in $children) {
    $child | Select-Object Status, Problem, InstanceId
    Get-PnpDeviceProperty -InstanceId $child.InstanceId -KeyName DEVPKEY_Device_Parent
    $key = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($child.InstanceId)\Device Parameters"
    Get-ItemPropertyValue -LiteralPath $key -Name PujjoAdspDiscovery
}
```

A `state=complete` report records the query status, returned version, size and controller ID. The method mask groups are `0x01` resources, `0x02` power, `0x04` IRQ, `0x08` stream lease, `0x10` stream control/position and `0x20` SPIB. `resourcesQueried` distinguishes a rejected ABI or missing method from a failed resource query. `ppContained` means an aligned eight-byte PPCAP header fits in the reported HDA BAR. `ipc4DspSpan` means the reported DSP BAR covers the highest mailbox end at `0xa1000`. These checks establish reported geometry. `bootAuthorized` is always zero.

## Firmware admission

The reusable V27 pieces are the pinned ADL-N firmware policy and parsing, ICCMAX and IPC4 protocol logic, and fresh FW_READY/version validation. Their controller-facing path needs a parent provider with requester-correct BDL and payload mappings, an exclusive per-stream lease with lifecycle serialization, synchronized IRQ unsubscribe, and DSP-only operations that leave HDMI resources owned by the bus. The same provider needs to retain or retire the mappings and backing through start failure, timeout, D0 exit, stop, rebalance, surprise removal and unload, including a proof for previously accepted transactions when BARs cannot be read. An interface version or method-presence match cannot provide that proof. A provider with documented lifetime semantics, or a separately reviewed parent change implementing them, is required before connecting the V27 loader.
