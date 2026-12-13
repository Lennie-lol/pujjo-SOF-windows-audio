# Pujjo V29 parent implementation and validation

**Offline only. Do not install the parent or bind the discovery driver again.** The installed CoolStar package and HDMI baseline have not been touched. No firmware, driver binaries, INF, catalog, certificate or trust change is part of this delivery.

The branch `pujjo-v29-parent-provider` starts at [draft PR #38](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/pull/38), commit `0b746ff7944a536fa4a0b67c0d77c338890a72ae`. The independent IPC correction is commit `1fb9eb6`. The parent overlay uses [CoolStar 1.0.6](https://github.com/coolstar/sklhdaudbus/tree/76dbc244c36645796df03c53ddc6122e059e2d62) with its license retained. V28 confirmed v1 on the installed binary. The exact correspondence between that binary and the public tag remains unverified.

## What runs and what stays blocked

The separate KMDF parent project compiles and links. Its D0 admission unconditionally returns `STATUS_NOT_SUPPORTED` before controller programming, reset or shared ring publication. No registry or build flag bypasses this check. Consequently a real ADSP child cannot currently reach the new interface. The host tests exercise its production methods with fake OS services. The existing V28 discovery project still queries only v1. Neither of the existing physical firmware gates was opened.

| Area | Implemented | Remaining limit |
|---|---|---|
| PCI DMA | PrepareHardware obtains a version 3 DMA adapter from the controller's PCI PDO. Separate CORB, RIRB, position and per-stream BDL mappings use the V27 directional MDL allocator. Roles, 32/64-bit span, alignment, geometry and mapping overlap are checked. | Actual directional allocation support and coherency on the target remain untested. There is no physical-address fallback. |
| Ownership | A separate GUID on the ADSP PDO exposes Stage, Subscribe and Release. One token identifies one FDO preparation and one immutable mapping set. The lease reserves both SD0 and SD7 under the same interrupt lock used by the codec and v1 allocators. An occupied slot fails the pair. A nonblocking parent idle hold is balanced on rollback and revoke. | No start, trigger, raw address or BAR access in the new ABI. Token identity is scoped to the referenced interface and loaded driver. |
| Firmware | Stage snapshots the image before hashing and parsing. It builds private two-entry playback and ICCMAX capture BDLs from HAL logical addresses. Only the signed payload is copied. Firmware, BDLs and CORB request device reads. ICCMAX, RIRB and position request device writes. | ICCMAX register programming, SPIB, guardband, PURGE, FW_READY and FW_CONFIG transport remain disconnected. The standalone V27 path assumes exclusive controller ownership and can disrupt HDMI. |
| IRQ and removal | A passive mutex serializes provider operations. Callback and context change under the interrupt lock. Teardown unpublishes both, releases that lock, drains queued DPCs, then frees private mappings and releases reservations. Surprise loss is sticky. The provider does no BAR I/O on revoke. ReleaseHardware also handles failed prepare and no-D0 removal. | Clients must release before dropping the interface and may not queue work outliving the DPC flush. Arbitrary child workers and the upstream graphics/codec callback lifetimes still need integration review before a live fork. |
| HDMI | The ordinary codec MDL path stages requester-mapped payloads and uses logical BDL addresses. The overlay removes the external raw BDL interface and rejects v1 PrepareDSP. The four upstream stream allocation loops observe the reservation bit. | This build cannot play HDMI. Verify the actual codec's interface choice, buffer sizes, FIFO reporting, DPC notification and stop/reuse behavior before any replacement is considered. No compatibility claim follows from the v1 discovery. |

The loader object in the parent defines only the shared parser and three private mapping/image helpers as external functions. The parent imports the DMA-adapter and CNG APIs. The source overlay rejects raw PFN, physical address and contiguous-memory shortcuts. Common-buffer creation and removal follow the [MDL mapping contract](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl). Unpublished unwind releases each HAL mapping with its original adapter, logical address, system address and rounded length before freeing pages and finally returning the adapter.

## Retirement is still the gating issue

The first potentially visible address matters even when RUN never asserts. The controller path records exposure before CORBLBASE. If forced into that unreachable state, release refuses to free or put the exposed owner. This is a diagnostic invariant only. A failed ReleaseHardware cannot extend Windows' mapping lifetime.

[PutDmaAdapter](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter) requires completion and resource cleanup before returning the adapter on stop. [KMDF surprise removal](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/surprise-removal-sequence) can lead directly to ReleaseHardware outside D0. [DetachDeviceEx](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_domain_detach_device_ex) documents detachment and [FlushDomain](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_flush_domain) documents translation invalidation. I found no contract in those interfaces or WDK 26100 guaranteeing both transaction retirement and mapping lifetime for 8086:54C8 after BAR loss.

The missing evidence must come from the Windows PCI/DMA or Intel platform owner. It must identify the supported API and PnP ordering that prevent new requests, resolve accepted reads, drain or contain posted writes, and keep the original IOVAs and backing isolated until legal unmap and adapter release. It must cover failed start, normal stop, D0 exit, rebalance and surprise loss. A per-requester trace should correlate the same BDF, mapping generation, last admitted transaction, containment completion and first permitted address reuse. A clean event log or working audio cannot supply this guarantee. Do not provoke removal or power faults to collect it.

## Independent IPC fix

DeviceAdd initializes the lifetime locks. IPC admission remains closed until allocation and initialization succeed. Both send paths acquire rundown under the admission lock. Closure blocks new senders and signals both events before waiting outside the spin lock. Cleanup runs once per buffer, and reprepare uses the [rundown reinitialization sequence](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/run-down-protection). Failed prepare cleans IPC before unmapping BARs. Normal release drains queued interrupt work first. This change does not authorize resume or firmware boot.

## Validation on the HP EliteDesk 800 G5 Desktop Mini

Windows 11 Pro build 26300, Visual Studio 2022 17.14.37906.3 and WDK 10.0.26100.0. Builds used x64 and signing off. The sandboxed linker initially failed with LNK1101. Rebuilding outside the sandbox with the same toolset succeeded.

| Target | Debug | Release |
|---|---|---|
| sof_windows_driver.sln | Pass | Pass |
| pujjo_rom_boot.vcxproj | Pass | Pass |
| pujjo_adsp_discovery.vcxproj | Pass | Pass |
| Pinned CoolStar parent overlay | Pass | Pass |

The clean-source allowlist passed all 75 executed commands. This includes the ten original synthetic V29 tests and new executable provider and IPC lifecycle tests. The PowerShell rollback fixtures passed separately. The optional Zephyr ELF case skipped because the ELF is absent. External topology and kernel-reference archive checks were skipped. DUT regression and sleep/wake were deliberately excluded. No physical driver, IRQ, playback, IOMMU or boot test was performed.

The pinned ADL-N file passed SHA-256, Git blob, parser and catalog checks. The parser reported ADSPFW 2.12.0.1, 25 modules and 704,512 payload bytes from a 707,036-byte file. This does not establish ROM authentication.

## Read-only evidence commands

Run each command in PowerShell from the folder containing the supplied collector. In the repository this is the scripts folder. No driver change, rescan, reboot, trace enablement or firmware operation is requested. Review instance paths and event text before sharing. Missing properties are reported as null.

**HP development machine** — already collected. Repeat only if the toolchain changes.

```powershell
.\ReadOnly-PujjoV29.ps1 -Machine HP | Out-File .\HP-v29.json -Encoding utf8
```

**Dell reference** — confirm the expected 8086:3198 controller, bus/child service versions, hashes, PCI location and reported DMA policy. If available, retain the existing SOF log covering first boot, playback, shutdown and subsequent boot. The earlier reference used IPC3. No new stress cycle is needed.

```powershell
.\ReadOnly-PujjoV29.ps1 -Machine Dell | Out-File .\Dell-v29.json -Encoding utf8
```

**Lenovo Pujjo** — establish the installed 54C8 bus hash, BDF/location, ADSP unbound status, graphics codec binding, remapping policy and existing fault records. Keep the original V28 rollback journal and the reported audible HDMI result. Do not force Code 28 or change the current binding.

```powershell
.\ReadOnly-PujjoV29.ps1 -Machine Pujjo | Out-File .\Pujjo-v29.json -Encoding utf8
```

The Dell and Pujjo paths were checked with synthetic PnP records. Neither physical laptop was accessed. The collector reports configuration and recent relevant System events. These reports can identify mismatches or prior failures. They cannot establish retirement.

## Reproduce from a clean source checkout

Use a Developer PowerShell with Python, GCC, G++, MinGW pthreads and Clang. Run source-only checks before building because they reject generated .sys and .inf files. The parent script reads the pinned Git object and expands it into a fresh sibling directory. It does not modify the source clone. Choose unused output directories.

```powershell
$env:CC = 'gcc'
$env:CXX = 'g++'
$env:CFLAGS = '-DPJ_HOST_THREADS -pthread'
python tests/run_offline_suite.py --logs ../v29-logs
.\tests\test_v29_rollback.ps1
git clone --branch 1.0.6 --depth 1 https://github.com/coolstar/sklhdaudbus.git ../coolstar-106
.\parent\Build-Review.ps1 -CoolStarRepo ../coolstar-106 -Destination ../v29-parent-build
foreach ($cfg in 'Debug','Release') {
    foreach ($project in 'sof_windows_driver.sln','pujjo_rom_boot.vcxproj','pujjo_adsp_discovery.vcxproj') {
        msbuild $project /t:Rebuild /p:Platform=x64 "/p:Configuration=$cfg" /p:SignMode=Off /p:TargetPlatformVersion=10.0.26100.0 /p:WindowsTargetPlatformVersion=10.0.26100.0
        if ($LASTEXITCODE) { throw "Build failed for $project $cfg" }
    }
}
```
