// SPDX-License-Identifier: GPL-2.0
/*
 * Access to the ISP configuration registers.
 *
 * Firmware can hide the ISP from the PCI bus and make it a function of the
 * graphics device. The registers of the PCI configuration space are then
 * reachable through the IOSF sideband, at the same offsets.
 */
#include <linux/pci.h>

#include <asm/iosf_mbi.h>

#include "atomisp_cmd.h"
#include "atomisp_config.h"
#include "atomisp_internal.h"
#include "atomisp-regs.h"

#define ATOMISP_IOSF_PORT	0x1c

/*
 * The graphics device delivers the interrupt when the ISP has no PCI
 * function, so the message signalled interrupt registers must stay unused.
 */
static bool atomisp_config_is_pci_irq_reg(int reg)
{
	return reg == PCI_INTERRUPT_LINE ||
	       (reg >= PCI_MSI_CAPID && reg < PCI_INTERRUPT_CTRL + 4);
}

static int atomisp_config_update(struct atomisp_device *isp, int reg, u32 mask, u32 val)
{
	int shift = (reg & 3) * 8;
	u32 old;
	int ret;

	reg &= ~3;

	ret = iosf_mbi_read(ATOMISP_IOSF_PORT, MBI_REG_READ, reg, &old);
	if (ret)
		return ret;

	/* The status half of this register clears bits written as 1. */
	if (reg == PCI_COMMAND)
		old &= 0xffff;

	old &= ~(mask << shift);
	old |= val << shift;

	return iosf_mbi_write(ATOMISP_IOSF_PORT, MBI_REG_WRITE, reg, old);
}

int atomisp_config_read_dword(struct atomisp_device *isp, int reg, u32 *val)
{
	if (isp->pdev)
		return pci_read_config_dword(isp->pdev, reg, val);

	return iosf_mbi_read(ATOMISP_IOSF_PORT, MBI_REG_READ, reg, val);
}

int atomisp_config_read_word(struct atomisp_device *isp, int reg, u16 *val)
{
	u32 tmp = 0;
	int ret;

	if (isp->pdev)
		return pci_read_config_word(isp->pdev, reg, val);

	ret = iosf_mbi_read(ATOMISP_IOSF_PORT, MBI_REG_READ, reg & ~3, &tmp);
	*val = tmp >> ((reg & 3) * 8);
	return ret;
}

int atomisp_config_read_byte(struct atomisp_device *isp, int reg, u8 *val)
{
	u32 tmp = 0;
	int ret;

	if (isp->pdev)
		return pci_read_config_byte(isp->pdev, reg, val);

	ret = iosf_mbi_read(ATOMISP_IOSF_PORT, MBI_REG_READ, reg & ~3, &tmp);
	*val = tmp >> ((reg & 3) * 8);
	return ret;
}

int atomisp_config_write_dword(struct atomisp_device *isp, int reg, u32 val)
{
	if (isp->pdev)
		return pci_write_config_dword(isp->pdev, reg, val);

	if (atomisp_config_is_pci_irq_reg(reg))
		return 0;

	return iosf_mbi_write(ATOMISP_IOSF_PORT, MBI_REG_WRITE, reg, val);
}

int atomisp_config_write_word(struct atomisp_device *isp, int reg, u16 val)
{
	if (isp->pdev)
		return pci_write_config_word(isp->pdev, reg, val);

	if (atomisp_config_is_pci_irq_reg(reg))
		return 0;

	return atomisp_config_update(isp, reg, 0xffff, val);
}

int atomisp_config_write_byte(struct atomisp_device *isp, int reg, u8 val)
{
	if (isp->pdev)
		return pci_write_config_byte(isp->pdev, reg, val);

	if (atomisp_config_is_pci_irq_reg(reg))
		return 0;

	return atomisp_config_update(isp, reg, 0xff, val);
}
