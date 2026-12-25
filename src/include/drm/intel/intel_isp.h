/* SPDX-License-Identifier: MIT */
/*
 * Interface between intel-gfx-isp and atomisp for systems where firmware makes
 * the image signal processor a function of the graphics device.
 */
#ifndef _INTEL_ISP_H_
#define _INTEL_ISP_H_

#include <linux/types.h>

#define INTEL_ISP_DEV_NAME	"intel-gfx-isp"

struct intel_display;

struct intel_isp_pdata {
	struct intel_display *display;
	/* Keeps the interrupt path running. May sleep, calls are balanced. */
	void (*set_display_power)(struct intel_display *display, bool on);
};

#endif
