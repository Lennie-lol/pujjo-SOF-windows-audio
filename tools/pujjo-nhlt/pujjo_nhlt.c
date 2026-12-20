// SPDX-License-Identifier: GPL-2.0-only
/* One-shot support query for the reviewed Pujjo1e HDAS AML. */
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt
#include <linux/acpi.h>
#include <linux/dmi.h>
#include <linux/module.h>
#include <linux/pci.h>

static const guid_t nhlt_guid =
	GUID_INIT(0xa69f886e, 0x6ceb, 0x4594, 0xa4, 0x1f, 0x7b, 0x5d,
		  0xce, 0x24, 0xc5, 0x53);

static int __init pujjo_query(void)
{
	union acpi_object *result;
	struct pci_dev *pdev;
	acpi_handle hdas;
	int ret = -ENODEV;

	if (!dmi_match(DMI_SYS_VENDOR, "Google") ||
	    !dmi_match(DMI_PRODUCT_NAME, "Pujjo1e") ||
	    !dmi_match(DMI_BIOS_VERSION, "MrChromebox-2609.0"))
		return -ENODEV;

	pdev = pci_get_domain_bus_and_slot(0, 0, PCI_DEVFN(31, 3));
	if (!pdev)
		return -ENODEV;
	if (pdev->vendor != PCI_VENDOR_ID_INTEL || pdev->device != 0x54c8 ||
	    ACPI_FAILURE(acpi_get_handle(NULL, "\\_SB.PCI0.HDAS", &hdas)) ||
	    ACPI_HANDLE(&pdev->dev) != hdas)
		goto out;

	/* NULL supplies an empty Arg3 package. Never request the address. */
	result = acpi_evaluate_dsm(hdas, &nhlt_guid, 1, 0, NULL);
	ret = -EIO;
	if (!result)
		goto out;
	ret = -EPROTO;
	if (result->type == ACPI_TYPE_BUFFER && result->buffer.length == 1 &&
	    result->buffer.pointer) {
		u8 mask = result->buffer.pointer[0];

		pr_info("HDAS NHLT rev1 fn0 = 0x%02x (%s)\n", mask,
			mask == 3 ? "advertised, contents unknown" :
			mask == 1 ? "not advertised" : "unexpected");
		if (mask == 1 || mask == 3)
			ret = 0;
	}
	ACPI_FREE(result);
out:
	pci_dev_put(pdev);
	return ret;
}

static void __exit pujjo_exit(void) {}
module_init(pujjo_query);
module_exit(pujjo_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Pujjo1e HDAS NHLT support query only");
