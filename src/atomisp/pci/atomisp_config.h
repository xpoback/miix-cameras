/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Access to the ISP configuration registers.
 */
#ifndef __ATOMISP_CONFIG_H__
#define __ATOMISP_CONFIG_H__

#include <linux/types.h>

struct atomisp_device;

int atomisp_config_read_byte(struct atomisp_device *isp, int reg, u8 *val);
int atomisp_config_read_word(struct atomisp_device *isp, int reg, u16 *val);
int atomisp_config_read_dword(struct atomisp_device *isp, int reg, u32 *val);
int atomisp_config_write_byte(struct atomisp_device *isp, int reg, u8 val);
int atomisp_config_write_word(struct atomisp_device *isp, int reg, u16 val);
int atomisp_config_write_dword(struct atomisp_device *isp, int reg, u32 val);

#endif /* __ATOMISP_CONFIG_H__ */
