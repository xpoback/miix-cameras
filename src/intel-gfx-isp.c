// SPDX-License-Identifier: GPL-2.0
/*
 * Platform device for a Bay Trail image signal processor hidden in the
 * graphics device.
 *
 * Firmware can hide the image signal processor from the PCI bus and describe
 * it as an ACPI child of the graphics device. This module hands its memory
 * window to atomisp. Its interrupt line ends in the display interrupt register,
 * which i915 owns, so a timer calls the interrupt handler while the processor
 * is powered.
 */

#include <linux/acpi.h>
#include <linux/hrtimer.h>
#include <linux/irq.h>
#include <linux/irqdesc.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#include <drm/intel/intel_isp.h>

#define VLV_GFX_ID	0x0f31
#define VLV_ISP_ID	0x0f38
#define VLV_ISP_ADR	0x0f38

static unsigned int poll_us = 1000;
module_param(poll_us, uint, 0644);
MODULE_PARM_DESC(poll_us, "Time between two interrupt checks in microseconds, 200 to 10000");

static struct pci_dev *gfx;
static struct platform_device *platdev;
static struct hrtimer poll_timer;
static int isp_irq;

static ktime_t poll_interval(void)
{
	return ns_to_ktime(clamp(READ_ONCE(poll_us), 200U, 10000U) * NSEC_PER_USEC);
}

static enum hrtimer_restart poll_fn(struct hrtimer *timer)
{
	generic_handle_irq_safe(isp_irq);
	hrtimer_forward_now(timer, poll_interval());
	return HRTIMER_RESTART;
}

static void isp_set_display_power(struct intel_display *unused, bool on)
{
	if (on) {
		pm_runtime_get_sync(&gfx->dev);
		hrtimer_start(&poll_timer, poll_interval(), HRTIMER_MODE_REL_HARD);
	} else {
		hrtimer_cancel(&poll_timer);
		pm_runtime_put(&gfx->dev);
	}
}

static int isp_get_window(struct resource *res)
{
	struct acpi_device *gfx_adev = ACPI_COMPANION(&gfx->dev);
	struct resource_entry *entry;
	struct acpi_device *adev;
	LIST_HEAD(list);
	int ret;

	if (!gfx_adev)
		return -ENODEV;

	adev = acpi_find_child_device(gfx_adev, VLV_ISP_ADR, false);
	if (!adev)
		return -ENODEV;

	ret = acpi_dev_get_memory_resources(adev, &list);
	if (ret < 0)
		return ret;

	ret = -ENODEV;
	entry = list_first_entry_or_null(&list, struct resource_entry, node);
	if (entry) {
		*res = (struct resource)DEFINE_RES_MEM(entry->res->start,
						       resource_size(entry->res));
		ret = 0;
	}
	acpi_dev_free_resource_list(&list);
	return ret;
}

static int __init intel_gfx_isp_init(void)
{
	static const struct pci_device_id isp_ids[] = {
		{ PCI_VDEVICE(INTEL, VLV_ISP_ID) },
		{}
	};
	struct intel_isp_pdata pdata = {
		.set_display_power = isp_set_display_power,
	};
	struct platform_device_info pinfo = {
		.name = INTEL_ISP_DEV_NAME,
		.id = PLATFORM_DEVID_NONE,
		.data = &pdata,
		.size_data = sizeof(pdata),
		.dma_mask = DMA_BIT_MASK(32),
	};
	struct resource res[2];
	int ret;

	if (pci_dev_present(isp_ids))
		return -ENODEV;

	gfx = pci_get_device(PCI_VENDOR_ID_INTEL, VLV_GFX_ID, NULL);
	if (!gfx)
		return -ENODEV;

	ret = isp_get_window(&res[0]);
	if (ret)
		goto err_put;

	isp_irq = irq_alloc_desc(0);
	if (isp_irq < 0) {
		ret = isp_irq;
		goto err_put;
	}

	hrtimer_init(&poll_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL_HARD);
	poll_timer.function = poll_fn;

	irq_set_chip_and_handler_name(isp_irq, &dummy_irq_chip, handle_simple_irq, "isp");
	irq_clear_status_flags(isp_irq, IRQ_NOREQUEST);

	res[1] = (struct resource)DEFINE_RES_IRQ(isp_irq);
	pinfo.parent = &gfx->dev;
	pinfo.res = res;
	pinfo.num_res = ARRAY_SIZE(res);

	platdev = platform_device_register_full(&pinfo);
	if (IS_ERR(platdev)) {
		ret = PTR_ERR(platdev);
		goto err_irq;
	}

	dev_info(&platdev->dev, "ISP window %pR\n", &res[0]);
	return 0;

err_irq:
	irq_free_desc(isp_irq);
err_put:
	pci_dev_put(gfx);
	return ret;
}
/*
 * There is no exit function: ipu_bridge attaches the description of the cameras
 * to the platform device and keeps it until shutdown.
 */
module_init(intel_gfx_isp_init);

/* Loads the module on systems with this graphics device, i915 stays its driver. */
static const struct pci_device_id intel_gfx_isp_ids[] = {
	{ PCI_VDEVICE(INTEL, VLV_GFX_ID) },
	{}
};
MODULE_DEVICE_TABLE(pci, intel_gfx_isp_ids);

MODULE_DESCRIPTION("Bay Trail image signal processor behind the graphics device");
MODULE_LICENSE("GPL");
