/* SPDX-License-Identifier: BSD-3-Clause */
#ifdef PJ_MANAGED_CLIENT
#include <ntddk.h>
typedef void *PFDO_CONTEXT;
extern "C" NTSTATUS PjControllerAdmission(PFDO_CONTEXT);
#else
#include "driver.h"
#endif

// Keep this decision separate from the engine so the Release build also
// compiles and links the full transport behind the closed hardware gate.
// There is no supported containment owner yet. This denies even controller
// rings before the first D0 write. No build flag or registry override.
NTSTATUS PjControllerAdmission(PFDO_CONTEXT)
{
    return STATUS_NOT_SUPPORTED;
}
