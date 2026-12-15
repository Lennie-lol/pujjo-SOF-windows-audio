/* SPDX-License-Identifier: BSD-3-Clause */
/* Compiled in Loader.c for the PCI parent. Never start the standalone
 * controller, its DMA enabler, or its ISR/DPC on this requester. */
VOID PjRunParentLoader(const PJ_LOADER_IO *io, const USHORT *expected,
                       PUCHAR mailbox, PJ_BOOT_RESULT *result)
{
    pj_ipc4_packet request;
    USHORT version[4];
    ULONG bytes = 0;
    NTSTATUS power;
    NTSTATUS status = io->Transfer(io->Context);
    NTSTATUS detach = io->Detach(io->Context);
    if (status == STATUS_SUCCESS) status = detach;
    if (status == STATUS_SUCCESS) {
        status = io->ReceiveReady(io->Context);
        if (status == STATUS_SUCCESS) result->ReadyAcknowledged = 1;
    }
    if (status == STATUS_SUCCESS) {
        /* Base firmware module 0, instance 0, FW_CONFIG parameter 7. */
        if (pj_ipc4_large_config_get(0, 0, 7, PJ_IPC4_MAX_MAILBOX_PAYLOAD,
                                     &request) != PJ_IPC4_VALID)
            status = STATUS_INVALID_PARAMETER;
        else
            status = io->Query(io->Context, &request, mailbox, &bytes);
    }
    if (status == STATUS_SUCCESS) {
        if (bytes > PJ_IPC4_MAX_MAILBOX_PAYLOAD ||
            pj_ipc4_fw_version(mailbox, bytes, version) != PJ_IPC4_VALID)
            status = STATUS_DEVICE_PROTOCOL_ERROR;
        else {
            ULONG i;
            for (i = 0; i < 4; ++i) {
                result->Version[i] = version[i];
                if (version[i] != expected[i]) status = STATUS_REVISION_MISMATCH;
            }
            result->VersionAcknowledged = 1;
        }
    }
    power = io->Shutdown(io->Context);
    result->ExchangeStatus = status;
    result->ShutdownStatus = detach != STATUS_SUCCESS ? detach : power;
}
