# Pujjo V30 IPC4 boot transaction

This branch starts at the supplied IPC acknowledgement fix `8ee9370`. It targets the Intel 8086:54C8 PCI function and the existing Google Pujjo revision 3 board guard. It is an unsigned code review target. **Physical admission is closed.** No INF, signing, binding or installation is provided for the new pair.

## Execution

* The new `pujjo_ipc4_client.vcxproj` builds an ADSP child. It queries only the private V3 GUID during PrepareHardware and requests one cold transaction on the first D0 entry. It releases the interface on teardown. The older discovery project is unchanged.
* The pinned CoolStar parent overlay publishes V2 staging and V3 boot on the ADSP PDO. It removes the legacy ADSP query interface that could export BARs. This intentionally breaks compatibility with v1 ADSP clients on the review parent. The existing physical bus is unchanged.
* The V3 request takes no path, addresses or caller-supplied configuration. The parent uses the existing Loader.c fixed-length reader for `\SystemRoot\System32\drivers\intel\sof-ipc4\adl-n\sof-adl-n.ri`, verifies a private snapshot with CNG and the manifest parser, and copies only the signed payload. An epoch and generation check rejects a file read spanning another lease or D0 transition.
* Under the lifecycle mutex, the requester owns the power reference, HAL mappings, both stream reservations and the IPC transaction. All stream allocations must be idle and frozen for a global flush. The parent refuses a pre-existing IPC callback or enabled IPC route. The synchronous transport polls with deadlines at PASSIVE_LEVEL and takes no sleeping wait under the interrupt lock.
* The parent build of Loader.c calls the private transport for SD7 playback, SD0 ICCMAX, core 0, ROM PURGE, INIT_DONE, RUN and FW_ENTERED. It requests independent local stop and detachment of both streams, rechecks ROM state, then waits for cold FW_READY and issues one base-firmware FW_CONFIG request. The shared IPC4 routines check reply correlation, status, single-block bounds, and the complete version tuple. The host copies reply bytes before acknowledging BUSY and DONE, then reads HIPCCTL before reporting completion. The standalone loader never takes a second adapter or interrupt owner in this path.
* This transaction ends in shutdown even on a successful exchange. It does not keep a runtime firmware session. Inspect the separate exchange, shutdown and retirement statuses in `PJ_BOOT_RESULT`. A returned version can coexist with a revision mismatch or failed shutdown.

## DMA lifetime

The first potentially visible BDL word marks the data and descriptor pair as exposed. The driver releases never-published pairs through the original adapter. An exposed pair remains in its original owner slots, even on partial publication or failed RUN. The controller ring exposure is tracked separately. Re-entry and adapter return are refused after unresolved exposure.

With live BARs the parent attempts bounded RUN clear, both SRST edges, BDL readback and detach, SPIB and guardband restoration, DSP stall, reset and power-down. It requires a matching position mapping, stable dedicated stream counts, no bidirectional engines, stopped descriptors and a fresh FCNTRL/FSTS completion for the HDA pipeline flush. It refuses to modify a foreign BDL. Orderly exit requests cancellation before waiting for the lifecycle mutex. Surprise loss is sticky and suppresses subsequent transport MMIO once observed.

HDA completion alone does not establish a Windows DMA release boundary. The platform must stop new traffic and drain or contain accepted reads and posted writes for the same requester and mapping generation, preserving backing and translations until release or assuming their ownership. This must also work during failed start, power loss, rebalance and removal without BAR access. Refusing ReleaseHardware cannot extend a Windows mapping lifetime. Retaining owners in a simulation demonstrates the refusal to free them early. It is insufficient as a live PnP strategy.

`PjControllerAdmission` therefore returns `STATUS_NOT_SUPPORTED` before controller programming and again at the public boot entry. There is no override. The standalone physical gates remain unchanged.

## Validation

Run `python tests/run_offline_suite.py --logs ../v30-results` and set `PUJJO_FIRMWARE_TEST_FILE` for the upstream pinned RI case. The parent harness links the production gate, checks denial through the child, then calls the private transaction on mock resources. Its validation double supplies manifest fields. The independent firmware tests check the actual SHA-256, Git blob and production parser. No simulated doorbell or metadata check demonstrates ROM authentication.

The GitHub workflow `parent-ipc4.yml` builds the pinned parent, V3 client and standalone ROM loader for x64 Debug and Release. It checks parent link maps and archives only logs, selected symbol names and hashes. The overlay build needs CoolStar sklhdaudbus commit `76dbc244c36645796df03c53ddc6122e059e2d62`. The branch contains the patch, not a second copy of the upstream repository.
