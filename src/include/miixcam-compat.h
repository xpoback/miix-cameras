/* SPDX-License-Identifier: GPL-2.0 */
/* Names of newer kernels, expressed with what Linux 6.1 offers. Included in every file. */
#ifndef _MIIXCAM_COMPAT_H_
#define _MIIXCAM_COMPAT_H_

#ifndef __ASSEMBLY__
#include <linux/gfp.h>
#include <linux/mm.h>
#include <media/v4l2-async.h>
#include <media/v4l2-common.h>
#include <media/v4l2-subdev.h>

static inline void vm_flags_set(struct vm_area_struct *vma, vm_flags_t flags)
{
	vma->vm_flags |= flags;
}

#define alloc_pages_bulk(gfp, nr, pages)	alloc_pages_bulk_array(gfp, nr, pages)

#define v4l2_async_connection			v4l2_async_subdev

static inline struct v4l2_mbus_framefmt *
v4l2_subdev_state_get_format(struct v4l2_subdev_state *state, unsigned int pad)
{
	return state ? &state->pads[pad].try_fmt : NULL;
}

static inline struct v4l2_rect *
v4l2_subdev_state_get_crop(struct v4l2_subdev_state *state, unsigned int pad)
{
	return state ? &state->pads[pad].try_crop : NULL;
}

static inline struct v4l2_rect *
v4l2_subdev_state_get_compose(struct v4l2_subdev_state *state, unsigned int pad)
{
	return state ? &state->pads[pad].try_compose : NULL;
}

#endif
#endif
