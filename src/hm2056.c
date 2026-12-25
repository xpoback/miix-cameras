// SPDX-License-Identifier: GPL-2.0-only
/*
 * Driver for the Himax HM2056 UXGA camera sensor
 *
 * The register settings are taken from the hm2056 driver in Intel's Android
 * kernels, Copyright (c) 2013 Intel Corporation.
 */

#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>

#include <media/v4l2-cci.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#define HM2056_NATIVE_WIDTH		1620
#define HM2056_NATIVE_HEIGHT		1220
#define HM2056_MCLK_FREQ		19200000

/* The sensor has no address auto-increment, registers are accessed bytewise. */
#define HM2056_REG_CHIP_ID_H		CCI_REG8(0x0001)
#define HM2056_REG_CHIP_ID_L		CCI_REG8(0x0002)
#define HM2056_CHIP_ID			0x2056
#define HM2056_REG_STREAM		CCI_REG8(0x0005)
#define HM2056_REG_READ_MODE		CCI_REG8(0x0006)
#define HM2056_REG_VBLANK_H		CCI_REG8(0x0010)
#define HM2056_REG_VBLANK_L		CCI_REG8(0x0011)
#define HM2056_REG_EXPOSURE_H		CCI_REG8(0x0015)
#define HM2056_REG_EXPOSURE_L		CCI_REG8(0x0016)
#define HM2056_REG_ANALOGUE_GAIN	CCI_REG8(0x0018)
#define HM2056_REG_DIGITAL_GAIN		CCI_REG8(0x001d)
#define HM2056_REG_COMMAND_UPDATE	CCI_REG8(0x0100)
#define HM2056_REG_AUTO_UPDATE		CCI_REG8(0x0101)
/* White balance gains in use, 8.8 fixed point, low byte first */
#define HM2056_REG_AWB_RED_L		CCI_REG8(0x032d)
#define HM2056_REG_AWB_RED_H		CCI_REG8(0x032e)
#define HM2056_REG_AWB_BLUE_L		CCI_REG8(0x0331)
#define HM2056_REG_AWB_BLUE_H		CCI_REG8(0x0332)
#define HM2056_REG_AUTO_CTRL		CCI_REG8(0x0380)
#define HM2056_AUTO_CTRL_DEFAULT	0xfc
#define HM2056_AUTO_CTRL_EXPOSURE	BIT(0)
#define HM2056_AUTO_CTRL_WHITE_BALANCE	BIT(1)
#define HM2056_REG_AUTO_EXPOSURE_MAX_H	CCI_REG8(0x038f)
#define HM2056_REG_AUTO_EXPOSURE_MAX_L	CCI_REG8(0x0390)
/* Step of the automatic exposure in lines */
#define HM2056_REG_EXPOSURE_STEP_H	CCI_REG8(0x0540)
#define HM2056_REG_EXPOSURE_STEP_L	CCI_REG8(0x0541)

#define HM2056_VBLANK_MIN		2
#define HM2056_VBLANK_MAX		0x3fff
#define HM2056_EXPOSURE_MARGIN		4

/* 1.0 in the digital gain register */
#define HM2056_DIGITAL_GAIN_UNITY	64
/* 1.0 in the white balance controls */
#define HM2056_BALANCE_UNITY		1024

struct hm2056_mode {
	u32 width;
	u32 height;
	/* Rows read out, at least the height */
	u32 rows;
	u32 hts;
	u32 vblank;
	unsigned int link_freq;
	const struct reg_sequence *regs;
	unsigned int num_regs;
};

struct hm2056 {
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct regmap *regmap;
	struct gpio_desc *reset;
	struct gpio_desc *powerdown;
	const struct hm2056_mode *mode;
	bool streaming;

	struct v4l2_ctrl_handler handler;
	/* Auto exposure cluster */
	struct v4l2_ctrl *exposure_auto;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *analogue_gain;
	struct v4l2_ctrl *digital_gain;
	struct v4l2_ctrl *power_line_freq;
	struct v4l2_ctrl *exposure_priority;
	/* Auto white balance cluster */
	struct v4l2_ctrl *white_balance_auto;
	struct v4l2_ctrl *red_balance;
	struct v4l2_ctrl *blue_balance;

	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *pixel_rate;
};

/* Single lane, 8 bits per pixel, double data rate */
static const s64 hm2056_link_freqs[] = {
	153600000,
	144000000,
};

#define HM2056_PIXEL_RATE(i)		(hm2056_link_freqs[i] / 4)

static const struct reg_sequence hm2056_init_regs[] = {
	{ 0x0022, 0x00 }, { 0x0020, 0x00 }, { 0x0025, 0x00 },
	{ 0x0026, 0x85 }, { 0x0027, 0x03 }, { 0x0028, 0xc0 },
	{ 0x002a, 0x2f }, { 0x002b, 0x04 }, { 0x002c, 0x0a },
	{ 0x0004, 0x10 }, { 0x0006, 0x00 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x000f, 0x00 }, { 0x0010, 0x00 },
	{ 0x0011, 0x02 }, { 0x0012, 0x04 }, { 0x0013, 0x20 },
	{ 0x0040, 0x20 }, { 0x0053, 0x0a }, { 0x0044, 0x06 },
	{ 0x0046, 0xd8 }, { 0x004a, 0x0a }, { 0x004b, 0x72 },
	{ 0x0075, 0x01 }, { 0x0070, 0x5f }, { 0x0071, 0xab },
	{ 0x0072, 0x55 }, { 0x0073, 0x50 }, { 0x0077, 0x04 },
	{ 0x0080, 0xc8 }, { 0x0082, 0xe2 }, { 0x0083, 0xf0 },
	{ 0x0085, 0x11 }, { 0x0086, 0x02 }, { 0x0087, 0x80 },
	{ 0x0088, 0x6c }, { 0x0089, 0x2e }, { 0x008a, 0x7d },
	{ 0x008d, 0x20 }, { 0x0090, 0x00 }, { 0x0091, 0x10 },
	{ 0x0092, 0x11 }, { 0x0093, 0x12 }, { 0x0094, 0x16 },
	{ 0x0095, 0x08 }, { 0x0096, 0x00 }, { 0x0097, 0x10 },
	{ 0x0098, 0x11 }, { 0x0099, 0x12 }, { 0x009a, 0x16 },
	{ 0x009b, 0x34 }, { 0x00a0, 0x00 }, { 0x00a1, 0x04 },
	{ 0x011f, 0xff }, { 0x0120, 0x13 }, { 0x0121, 0x01 },
	{ 0x0122, 0x39 }, { 0x0123, 0xc2 }, { 0x0124, 0xce },
	{ 0x0125, 0x20 }, { 0x0126, 0x50 }, { 0x0128, 0x1f },
	{ 0x0132, 0x10 }, { 0x0136, 0x0a }, { 0x0131, 0xb8 },
	{ 0x0140, 0x14 }, { 0x0141, 0x0a }, { 0x0142, 0x14 },
	{ 0x0143, 0x0a }, { 0x0144, 0x00 }, { 0x0145, 0x00 },
	{ 0x0146, 0x20 }, { 0x0147, 0x0a }, { 0x0148, 0x10 },
	{ 0x0149, 0x0c }, { 0x014a, 0x80 }, { 0x014b, 0x80 },
	{ 0x014c, 0x2e }, { 0x014d, 0x2e }, { 0x014e, 0x05 },
	{ 0x014f, 0x05 }, { 0x0150, 0x0d }, { 0x0155, 0x00 },
	{ 0x0156, 0x10 }, { 0x0157, 0x0a }, { 0x0158, 0x0a },
	{ 0x0159, 0x0a }, { 0x015a, 0x05 }, { 0x015b, 0x05 },
	{ 0x015c, 0x05 }, { 0x015d, 0x05 }, { 0x015e, 0x08 },
	{ 0x015f, 0xff }, { 0x0160, 0x50 }, { 0x0161, 0x20 },
	{ 0x0162, 0x14 }, { 0x0163, 0x0a }, { 0x0164, 0x10 },
	{ 0x0165, 0x08 }, { 0x0166, 0x0a }, { 0x018c, 0x24 },
	{ 0x018d, 0x04 }, { 0x018e, 0x00 }, { 0x018f, 0x11 },
	{ 0x0190, 0x87 }, { 0x0191, 0x47 }, { 0x0192, 0x48 },
	{ 0x0193, 0x64 }, { 0x0194, 0x32 }, { 0x0195, 0xc8 },
	{ 0x0196, 0x96 }, { 0x0197, 0x64 }, { 0x0198, 0x32 },
	{ 0x0199, 0x14 }, { 0x019a, 0x20 }, { 0x019b, 0x14 },
	{ 0x01ba, 0x10 }, { 0x01bb, 0x04 }, { 0x01d8, 0x40 },
	{ 0x01de, 0x60 }, { 0x01e4, 0x04 }, { 0x01e5, 0x04 },
	{ 0x01e6, 0x04 }, { 0x01f2, 0x0c }, { 0x01f3, 0x14 },
	{ 0x01f8, 0x04 }, { 0x01f9, 0x0c }, { 0x01fe, 0x02 },
	{ 0x01ff, 0x04 }, { 0x0380, 0xfc }, { 0x0381, 0x4a },
	{ 0x0382, 0x36 }, { 0x038a, 0x40 }, { 0x038b, 0x08 },
	{ 0x038c, 0xc1 }, { 0x038e, 0x40 }, { 0x038f, 0x09 },
	{ 0x0390, 0xd0 }, { 0x0391, 0x05 }, { 0x0393, 0x80 },
	{ 0x0395, 0x21 }, { 0x0420, 0x84 }, { 0x0421, 0x00 },
	{ 0x0422, 0x00 }, { 0x0423, 0x83 }, { 0x0466, 0x14 },
	{ 0x0460, 0x01 }, { 0x0461, 0xff }, { 0x0462, 0xff },
	{ 0x0478, 0x01 }, { 0x047a, 0x00 }, { 0x047b, 0x00 },
	{ 0x0540, 0x00 }, { 0x0541, 0x9d }, { 0x0542, 0x00 },
	{ 0x0543, 0xbc }, { 0x05e4, 0x00 }, { 0x05e5, 0x00 },
	{ 0x05e6, 0x53 }, { 0x05e7, 0x06 }, { 0x0698, 0x00 },
	{ 0x0699, 0x00 }, { 0x0b20, 0xae }, { 0x007c, 0x09 },
	{ 0x0078, 0x80 }, { 0x007d, 0x3e }, { 0x0b02, 0x01 },
	{ 0x0b03, 0x03 }, { 0x0b04, 0x01 }, { 0x0b05, 0x08 },
	{ 0x0b06, 0x02 }, { 0x0b07, 0x28 }, { 0x0b0e, 0x0b },
	{ 0x0b0f, 0x04 }, { 0x0b22, 0x02 }, { 0x0b39, 0x03 },
	{ 0x0b11, 0x7f }, { 0x0b12, 0x7f }, { 0x0b17, 0xe0 },
	{ 0x0b22, 0x02 }, { 0x0b30, 0x0f }, { 0x0b31, 0x02 },
	{ 0x0b32, 0x00 }, { 0x0b33, 0x00 }, { 0x0b35, 0x00 },
	{ 0x0b36, 0x00 }, { 0x0b37, 0x00 }, { 0x0b38, 0x00 },
	{ 0x0b39, 0x03 }, { 0x0b3a, 0x00 }, { 0x0b3b, 0x12 },
	{ 0x0b3f, 0x01 }, { 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_1616x1216_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x00 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x0012, 0x04 }, { 0x0013, 0x00 },
	{ 0x002a, 0x2f }, { 0x0071, 0xab }, { 0x0074, 0x13 },
	{ 0x0082, 0xe2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x87 }, { 0x0192, 0x48 }, { 0x05e4, 0x02 },
	{ 0x05e5, 0x00 }, { 0x05e6, 0x51 }, { 0x05e7, 0x06 },
	{ 0x05e8, 0x02 }, { 0x05e9, 0x00 }, { 0x05ea, 0xc1 },
	{ 0x05eb, 0x04 }, { 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_1296x736_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x04 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x0012, 0x08 }, { 0x0013, 0x00 },
	{ 0x002a, 0x2f }, { 0x0071, 0x99 }, { 0x0074, 0x13 },
	{ 0x0082, 0xe2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x87 }, { 0x0192, 0x48 }, { 0x05e4, 0x00 },
	{ 0x05e5, 0x00 }, { 0x05e6, 0x0f }, { 0x05e7, 0x05 },
	{ 0x05e8, 0x26 }, { 0x05e9, 0x00 }, { 0x05ea, 0x05 },
	{ 0x05eb, 0x03 }, { 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_656x496_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x00 }, { 0x000d, 0x11 },
	{ 0x000e, 0x11 }, { 0x0012, 0x1c }, { 0x0013, 0x01 },
	{ 0x002a, 0x2c }, { 0x0071, 0xff }, { 0x0074, 0x1b },
	{ 0x0082, 0xa2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x80 }, { 0x0192, 0x48 }, { 0x05e4, 0x4e },
	{ 0x05e5, 0x00 }, { 0x05e6, 0xdd }, { 0x05e7, 0x02 },
	{ 0x05e8, 0x40 }, { 0x05e9, 0x00 }, { 0x05ea, 0x2f },
	{ 0x05eb, 0x02 }, { 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_1620x1220_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x00 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x0012, 0x04 }, { 0x0013, 0x00 },
	{ 0x002a, 0x2f }, { 0x0071, 0xab }, { 0x0074, 0x13 },
	{ 0x0082, 0xe2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x87 }, { 0x0192, 0x48 }, { 0x05e6, 0x53 },
	{ 0x05e7, 0x06 }, { 0x05ea, 0xc3 }, { 0x05eb, 0x04 },
	{ 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_1296x812_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x04 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x0012, 0x08 }, { 0x0013, 0x00 },
	{ 0x002a, 0x2f }, { 0x0071, 0x99 }, { 0x0074, 0x13 },
	{ 0x0082, 0xe2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x87 }, { 0x0192, 0x48 }, { 0x05e4, 0x00 },
	{ 0x05e5, 0x00 }, { 0x05e6, 0x0f }, { 0x05e7, 0x05 },
	{ 0x05e8, 0x00 }, { 0x05e9, 0x00 }, { 0x05ea, 0x2b },
	{ 0x05eb, 0x03 }, { 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_1296x732_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x08 }, { 0x000d, 0x00 },
	{ 0x000e, 0x00 }, { 0x0012, 0x08 }, { 0x0013, 0x00 },
	{ 0x002a, 0x2f }, { 0x0071, 0x99 }, { 0x0074, 0x13 },
	{ 0x0082, 0xe2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x87 }, { 0x0192, 0x50 }, { 0x05e6, 0x0f },
	{ 0x05e7, 0x05 }, { 0x05ea, 0xdb }, { 0x05eb, 0x02 },
	{ 0x0024, 0x40 },
};

static const struct reg_sequence hm2056_812x626_regs[] = {
	{ 0x0024, 0x00 }, { 0x0006, 0x00 }, { 0x000d, 0x11 },
	{ 0x000e, 0x11 }, { 0x0012, 0x1c }, { 0x0013, 0x01 },
	{ 0x002a, 0x2c }, { 0x0071, 0xff }, { 0x0074, 0x1b },
	{ 0x0082, 0xa2 }, { 0x0131, 0xb8 }, { 0x0144, 0x00 },
	{ 0x0190, 0x80 }, { 0x0192, 0x48 }, { 0x05e6, 0x2b },
	{ 0x05e7, 0x03 }, { 0x05ea, 0x71 }, { 0x05eb, 0x02 },
	{ 0x0024, 0x40 },
};

#define HM2056_MODE(w, h, _rows, _hts, _vblank, _link_freq) {	\
	.width = w,						\
	.height = h,						\
	.rows = _rows,						\
	.hts = _hts,						\
	.vblank = _vblank,					\
	.link_freq = _link_freq,				\
	.regs = hm2056_##w##x##h##_regs,			\
	.num_regs = ARRAY_SIZE(hm2056_##w##x##h##_regs),	\
}

static const struct hm2056_mode hm2056_modes[] = {
	HM2056_MODE(1620, 1220, 1220, 1919, 138, 0),
	HM2056_MODE(1296, 812, 812, 1595, 141, 0),
	HM2056_MODE(1296, 732, 732, 1595, 142, 0),
	/* Standard sizes with a border of 16 pixels */
	HM2056_MODE(1616, 1216, 1220, 1919, 138, 0),
	HM2056_MODE(1296, 736, 812, 1595, 141, 0),
	HM2056_MODE(656, 496, 626, 1223, 314, 1),
	/* 2x2 binning */
	HM2056_MODE(812, 626, 626, 1223, 314, 1),
};

static inline struct hm2056 *to_hm2056(struct v4l2_subdev *sd)
{
	return container_of(sd, struct hm2056, sd);
}

static int hm2056_update_exposure_range(struct hm2056 *sensor)
{
	int max = sensor->mode->rows + sensor->vblank->val -
		  HM2056_EXPOSURE_MARGIN;

	return __v4l2_ctrl_modify_range(sensor->exposure, 1, max, 1, 600);
}

static void hm2056_write16(struct hm2056 *sensor, u32 reg_high, u32 reg_low,
			   u32 val, int *err)
{
	cci_write(sensor->regmap, reg_high, val >> 8, err);
	cci_write(sensor->regmap, reg_low, val & 0xff, err);
}

static int hm2056_read16(struct hm2056 *sensor, u32 reg_high, u32 reg_low,
			 u32 *val)
{
	u64 high, low;
	int ret = 0;

	cci_read(sensor->regmap, reg_high, &high, &ret);
	cci_read(sensor->regmap, reg_low, &low, &ret);
	if (!ret)
		*val = high << 8 | low;

	return ret;
}

static int hm2056_write_exposure(struct hm2056 *sensor)
{
	bool enable = sensor->exposure_auto->val == V4L2_EXPOSURE_AUTO;
	int ret = 0;

	cci_update_bits(sensor->regmap, HM2056_REG_AUTO_CTRL,
			HM2056_AUTO_CTRL_EXPOSURE,
			enable ? HM2056_AUTO_CTRL_EXPOSURE : 0, &ret);
	if (enable)
		return ret;

	hm2056_write16(sensor, HM2056_REG_EXPOSURE_H, HM2056_REG_EXPOSURE_L,
		       sensor->exposure->val, &ret);
	cci_write(sensor->regmap, HM2056_REG_ANALOGUE_GAIN,
		  sensor->analogue_gain->val, &ret);
	cci_write(sensor->regmap, HM2056_REG_DIGITAL_GAIN,
		  sensor->digital_gain->val, &ret);

	return ret;
}

/*
 * The automatic exposure works in steps of half a period of the mains frequency
 * and extends the frame when the exposure does not fit. It prefers a long
 * exposure over gain, so limit it to one frame to keep the frame rate. With
 * exposure priority it may halve the frame rate.
 */
static int hm2056_write_exposure_limits(struct hm2056 *sensor)
{
	const struct hm2056_mode *mode = sensor->mode;
	u32 rate = (u32)HM2056_PIXEL_RATE(mode->link_freq) / mode->hts;
	bool is_60hz = sensor->power_line_freq->val ==
		       V4L2_CID_POWER_LINE_FREQUENCY_60HZ;
	u32 step = rate / (is_60hz ? 120 : 100);
	u32 max = mode->rows + sensor->vblank->val;
	int ret = 0;

	if (sensor->exposure_priority->val)
		max *= 2;
	max = rounddown(max - HM2056_EXPOSURE_MARGIN, step);

	hm2056_write16(sensor, HM2056_REG_EXPOSURE_STEP_H,
		       HM2056_REG_EXPOSURE_STEP_L, step, &ret);
	hm2056_write16(sensor, HM2056_REG_AUTO_EXPOSURE_MAX_H,
		       HM2056_REG_AUTO_EXPOSURE_MAX_L, max, &ret);

	return ret;
}

static int hm2056_g_volatile_ctrl(struct v4l2_ctrl *ctrl)
{
	struct hm2056 *sensor = container_of(ctrl->handler, struct hm2056,
					     handler);
	u64 val;
	int ret;

	/* The registers can only be read while the sensor is on. */
	if (!pm_runtime_get_if_in_use(sensor->sd.dev))
		return 0;

	ret = 0;
	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE_AUTO:
		ret = hm2056_read16(sensor, HM2056_REG_EXPOSURE_H,
				    HM2056_REG_EXPOSURE_L,
				    &sensor->exposure->val);
		if (!cci_read(sensor->regmap, HM2056_REG_ANALOGUE_GAIN, &val,
			      &ret))
			sensor->analogue_gain->val = val;
		if (!cci_read(sensor->regmap, HM2056_REG_DIGITAL_GAIN, &val,
			      &ret))
			sensor->digital_gain->val = val;
		break;
	case V4L2_CID_AUTO_WHITE_BALANCE:
		ret = hm2056_read16(sensor, HM2056_REG_AWB_RED_H,
				    HM2056_REG_AWB_RED_L,
				    &sensor->red_balance->val);
		if (ret)
			break;
		ret = hm2056_read16(sensor, HM2056_REG_AWB_BLUE_H,
				    HM2056_REG_AWB_BLUE_L,
				    &sensor->blue_balance->val);
		if (ret)
			break;
		sensor->red_balance->val *= HM2056_BALANCE_UNITY / 256;
		sensor->blue_balance->val *= HM2056_BALANCE_UNITY / 256;
		break;
	default:
		ret = -EINVAL;
		break;
	}

	pm_runtime_put(sensor->sd.dev);

	return ret;
}

static int hm2056_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct hm2056 *sensor = container_of(ctrl->handler, struct hm2056,
					     handler);
	int ret;

	if (ctrl->id == V4L2_CID_VBLANK) {
		ret = hm2056_update_exposure_range(sensor);
		if (ret)
			return ret;
	}

	/* The controls are written when streaming starts. */
	if (!pm_runtime_get_if_in_use(sensor->sd.dev))
		return 0;

	ret = 0;
	switch (ctrl->id) {
	case V4L2_CID_VBLANK:
		hm2056_write16(sensor, HM2056_REG_VBLANK_H, HM2056_REG_VBLANK_L,
			       ctrl->val, &ret);
		if (!ret)
			ret = hm2056_write_exposure_limits(sensor);
		break;
	case V4L2_CID_POWER_LINE_FREQUENCY:
	case V4L2_CID_EXPOSURE_AUTO_PRIORITY:
		ret = hm2056_write_exposure_limits(sensor);
		break;
	case V4L2_CID_EXPOSURE_AUTO:
		ret = hm2056_write_exposure(sensor);
		break;
	case V4L2_CID_AUTO_WHITE_BALANCE:
		cci_update_bits(sensor->regmap, HM2056_REG_AUTO_CTRL,
				HM2056_AUTO_CTRL_WHITE_BALANCE,
				ctrl->val ? HM2056_AUTO_CTRL_WHITE_BALANCE : 0,
				&ret);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	cci_write(sensor->regmap, HM2056_REG_COMMAND_UPDATE, 1, &ret);
	cci_write(sensor->regmap, HM2056_REG_AUTO_UPDATE, 1, &ret);

	pm_runtime_put(sensor->sd.dev);

	return ret;
}

static const struct v4l2_ctrl_ops hm2056_ctrl_ops = {
	.g_volatile_ctrl = hm2056_g_volatile_ctrl,
	.s_ctrl = hm2056_s_ctrl,
};

static void hm2056_fill_format(const struct hm2056_mode *mode,
			       struct v4l2_mbus_framefmt *fmt)
{
	memset(fmt, 0, sizeof(*fmt));
	fmt->width = mode->width;
	fmt->height = mode->height;
	fmt->code = MEDIA_BUS_FMT_SGRBG8_1X8;
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
}

static int hm2056_set_mode(struct hm2056 *sensor,
			   const struct hm2056_mode *mode)
{
	int ret;

	if (mode == sensor->mode)
		return 0;

	sensor->mode = mode;

	ret = __v4l2_ctrl_s_ctrl(sensor->link_freq, mode->link_freq);
	if (ret)
		return ret;

	ret = __v4l2_ctrl_s_ctrl_int64(sensor->pixel_rate,
				       HM2056_PIXEL_RATE(mode->link_freq));
	if (ret)
		return ret;

	ret = __v4l2_ctrl_modify_range(sensor->hblank, mode->hts - mode->width,
				       mode->hts - mode->width, 1,
				       mode->hts - mode->width);
	if (ret)
		return ret;

	ret = __v4l2_ctrl_modify_range(sensor->vblank, HM2056_VBLANK_MIN,
				       HM2056_VBLANK_MAX, 1, mode->vblank);
	if (ret)
		return ret;

	ret = __v4l2_ctrl_s_ctrl(sensor->vblank, mode->vblank);
	if (ret)
		return ret;

	return hm2056_update_exposure_range(sensor);
}

static int hm2056_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *format)
{
	const struct hm2056_mode *mode;

	if (format->which == V4L2_SUBDEV_FORMAT_ACTIVE &&
	    to_hm2056(sd)->streaming)
		return -EBUSY;

	mode = v4l2_find_nearest_size(hm2056_modes, ARRAY_SIZE(hm2056_modes),
				      width, height, format->format.width,
				      format->format.height);

	hm2056_fill_format(mode, &format->format);
	*v4l2_subdev_state_get_format(state, 0) = format->format;

	if (format->which == V4L2_SUBDEV_FORMAT_ACTIVE)
		return hm2056_set_mode(to_hm2056(sd), mode);

	return 0;
}

static int hm2056_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_BOUNDS:
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_NATIVE_SIZE:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = HM2056_NATIVE_WIDTH;
		sel->r.height = HM2056_NATIVE_HEIGHT;
		return 0;
	default:
		return -EINVAL;
	}
}

static int hm2056_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;

	code->code = MEDIA_BUS_FMT_SGRBG8_1X8;

	return 0;
}

static int hm2056_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(hm2056_modes))
		return -EINVAL;

	fse->min_width = hm2056_modes[fse->index].width;
	fse->max_width = fse->min_width;
	fse->min_height = hm2056_modes[fse->index].height;
	fse->max_height = fse->min_height;

	return 0;
}

static int hm2056_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
{
	unsigned int i;

	if (fie->index)
		return -EINVAL;

	for (i = 0; i < ARRAY_SIZE(hm2056_modes); i++) {
		const struct hm2056_mode *mode = &hm2056_modes[i];

		if (mode->width != fie->width || mode->height != fie->height)
			continue;

		fie->interval.numerator = mode->hts *
					  (mode->rows + mode->vblank);
		fie->interval.denominator = HM2056_PIXEL_RATE(mode->link_freq);

		return 0;
	}

	return -EINVAL;
}

static int hm2056_get_frame_interval(struct v4l2_subdev *sd,
				     struct v4l2_subdev_frame_interval *fi)
{
	struct hm2056 *sensor = to_hm2056(sd);
	const struct hm2056_mode *mode = sensor->mode;

	fi->interval.numerator = mode->hts *
				 (mode->rows + sensor->vblank->val);
	fi->interval.denominator = HM2056_PIXEL_RATE(mode->link_freq);

	return 0;
}

static int hm2056_power_off(struct device *dev)
{
	struct hm2056 *sensor = to_hm2056(dev_get_drvdata(dev));

	gpiod_set_value_cansleep(sensor->reset, 1);
	gpiod_set_value_cansleep(sensor->powerdown, 1);

	return 0;
}

static int hm2056_power_on(struct device *dev)
{
	struct hm2056 *sensor = to_hm2056(dev_get_drvdata(dev));

	/* ACPI has switched on the supplies and the clock. */
	fsleep(5 * USEC_PER_MSEC);
	gpiod_set_value_cansleep(sensor->powerdown, 0);
	fsleep(5 * USEC_PER_MSEC);
	gpiod_set_value_cansleep(sensor->reset, 0);
	fsleep(20 * USEC_PER_MSEC);

	return 0;
}

static int hm2056_enable_stream(struct v4l2_subdev *sd)
{
	struct hm2056 *sensor = to_hm2056(sd);
	const struct hm2056_mode *mode = sensor->mode;
	int ret;

	ret = pm_runtime_resume_and_get(sd->dev);
	if (ret)
		return ret;

	ret = regmap_multi_reg_write(sensor->regmap, hm2056_init_regs,
				     ARRAY_SIZE(hm2056_init_regs));
	if (ret)
		goto error_power;

	ret = regmap_multi_reg_write(sensor->regmap, mode->regs,
				     mode->num_regs);
	if (ret)
		goto error_power;

	ret = __v4l2_ctrl_handler_setup(&sensor->handler);
	if (ret)
		goto error_power;

	cci_write(sensor->regmap, CCI_REG8(0x0000), 1, &ret);
	cci_write(sensor->regmap, HM2056_REG_COMMAND_UPDATE, 1, &ret);
	cci_write(sensor->regmap, HM2056_REG_AUTO_UPDATE, 1, &ret);
	cci_write(sensor->regmap, HM2056_REG_STREAM, 1, &ret);
	if (ret)
		goto error_power;

	return 0;

error_power:
	pm_runtime_put(sd->dev);

	return ret;
}

static int hm2056_disable_stream(struct v4l2_subdev *sd)
{
	struct hm2056 *sensor = to_hm2056(sd);
	int ret;

	ret = cci_write(sensor->regmap, HM2056_REG_STREAM, 0, NULL);

	/* The sensor finishes the current frame before it stops. */
	fsleep(100 * USEC_PER_MSEC);

	pm_runtime_put(sd->dev);

	return ret;
}

static int hm2056_s_stream(struct v4l2_subdev *sd, int enable)
{
	struct hm2056 *sensor = to_hm2056(sd);
	struct v4l2_subdev_state *state;
	int ret = 0;

	state = v4l2_subdev_lock_and_get_active_state(sd);
	if (sensor->streaming != !!enable) {
		ret = enable ? hm2056_enable_stream(sd) : hm2056_disable_stream(sd);
		if (!ret || !enable)
			sensor->streaming = enable;
	}
	v4l2_subdev_unlock_state(state);

	return ret;
}

static int hm2056_init_state(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *state)
{
	hm2056_fill_format(&hm2056_modes[0],
			   v4l2_subdev_state_get_format(state, 0));

	return 0;
}

static const struct v4l2_subdev_video_ops hm2056_video_ops = {
	.s_stream = hm2056_s_stream,
	.g_frame_interval = hm2056_get_frame_interval,
};

static const struct v4l2_subdev_pad_ops hm2056_pad_ops = {
	.init_cfg = hm2056_init_state,
	.enum_mbus_code = hm2056_enum_mbus_code,
	.enum_frame_size = hm2056_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = hm2056_set_fmt,
	.get_selection = hm2056_get_selection,
	.enum_frame_interval = hm2056_enum_frame_interval,
};

static const struct v4l2_subdev_ops hm2056_ops = {
	.video = &hm2056_video_ops,
	.pad = &hm2056_pad_ops,
};

static int hm2056_init_controls(struct hm2056 *sensor)
{
	const struct hm2056_mode *mode = sensor->mode;
	struct v4l2_ctrl_handler *hdl = &sensor->handler;
	const struct v4l2_ctrl_ops *ops = &hm2056_ctrl_ops;
	int max = mode->rows + mode->vblank - HM2056_EXPOSURE_MARGIN;

	v4l2_ctrl_handler_init(hdl, 13);

	sensor->exposure_auto =
		v4l2_ctrl_new_std_menu(hdl, ops, V4L2_CID_EXPOSURE_AUTO,
				       V4L2_EXPOSURE_MANUAL, 0,
				       V4L2_EXPOSURE_AUTO);
	sensor->exposure = v4l2_ctrl_new_std(hdl, ops, V4L2_CID_EXPOSURE, 1,
					     max, 1, 600);
	sensor->analogue_gain = v4l2_ctrl_new_std(hdl, ops,
						  V4L2_CID_ANALOGUE_GAIN,
						  0, 3, 1, 1);
	sensor->digital_gain = v4l2_ctrl_new_std(hdl, ops,
						 V4L2_CID_DIGITAL_GAIN,
						 HM2056_DIGITAL_GAIN_UNITY,
						 255, 1,
						 HM2056_DIGITAL_GAIN_UNITY);

	sensor->power_line_freq =
		v4l2_ctrl_new_std_menu(hdl, ops, V4L2_CID_POWER_LINE_FREQUENCY,
				       V4L2_CID_POWER_LINE_FREQUENCY_60HZ,
				       BIT(V4L2_CID_POWER_LINE_FREQUENCY_DISABLED),
				       V4L2_CID_POWER_LINE_FREQUENCY_50HZ);
	sensor->exposure_priority =
		v4l2_ctrl_new_std(hdl, ops, V4L2_CID_EXPOSURE_AUTO_PRIORITY,
				  0, 1, 1, 0);

	sensor->white_balance_auto =
		v4l2_ctrl_new_std(hdl, ops, V4L2_CID_AUTO_WHITE_BALANCE,
				  0, 1, 1, 1);
	/* The gains can be read but not set. */
	sensor->red_balance = v4l2_ctrl_new_std(hdl, ops, V4L2_CID_RED_BALANCE,
						0, 4095, 1,
						HM2056_BALANCE_UNITY);
	sensor->blue_balance = v4l2_ctrl_new_std(hdl, ops,
						 V4L2_CID_BLUE_BALANCE,
						 0, 4095, 1,
						 HM2056_BALANCE_UNITY);

	sensor->vblank = v4l2_ctrl_new_std(hdl, ops, V4L2_CID_VBLANK,
					   HM2056_VBLANK_MIN, HM2056_VBLANK_MAX,
					   1, mode->vblank);
	sensor->hblank = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_HBLANK,
					   mode->hts - mode->width,
					   mode->hts - mode->width, 1,
					   mode->hts - mode->width);
	sensor->link_freq = v4l2_ctrl_new_int_menu(hdl, NULL, V4L2_CID_LINK_FREQ,
						   ARRAY_SIZE(hm2056_link_freqs) - 1,
						   0, hm2056_link_freqs);
	sensor->pixel_rate = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_PIXEL_RATE,
					       0, HM2056_PIXEL_RATE(0), 1,
					       HM2056_PIXEL_RATE(0));
	if (hdl->error)
		return hdl->error;

	v4l2_ctrl_auto_cluster(4, &sensor->exposure_auto, V4L2_EXPOSURE_MANUAL,
			       true);
	v4l2_ctrl_cluster(3, &sensor->white_balance_auto);
	sensor->red_balance->flags |= V4L2_CTRL_FLAG_READ_ONLY |
				      V4L2_CTRL_FLAG_VOLATILE;
	sensor->blue_balance->flags |= V4L2_CTRL_FLAG_READ_ONLY |
				       V4L2_CTRL_FLAG_VOLATILE;

	sensor->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	sensor->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	sensor->sd.ctrl_handler = hdl;

	return 0;
}

static int hm2056_check_hwcfg(struct device *dev)
{
	struct v4l2_fwnode_endpoint bus_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	struct fwnode_handle *ep;
	unsigned int i, j;
	u32 mclk;
	int ret;

	/* On ACPI systems the bridge code adds the endpoint later. */
	ep = fwnode_graph_get_endpoint_by_id(dev_fwnode(dev), 0, 0, 0);
	if (!ep)
		return dev_err_probe(dev, -EPROBE_DEFER,
				     "waiting for fwnode graph endpoint\n");

	ret = v4l2_fwnode_endpoint_alloc_parse(ep, &bus_cfg);
	fwnode_handle_put(ep);
	if (ret)
		return dev_err_probe(dev, ret, "parsing endpoint failed\n");

	ret = fwnode_property_read_u32(dev_fwnode(dev), "clock-frequency",
				       &mclk);
	if (ret) {
		dev_err_probe(dev, ret, "reading clock-frequency failed\n");
		goto out_free;
	}

	if (mclk != HM2056_MCLK_FREQ) {
		ret = dev_err_probe(dev, -EINVAL,
				    "external clock %u is not supported\n",
				    mclk);
		goto out_free;
	}

	if (bus_cfg.bus.mipi_csi2.num_data_lanes != 1) {
		ret = dev_err_probe(dev, -EINVAL,
				    "%u data lanes are not supported\n",
				    bus_cfg.bus.mipi_csi2.num_data_lanes);
		goto out_free;
	}

	ret = -ENOENT;
	for (i = 0; i < bus_cfg.nr_of_link_frequencies; i++)
		for (j = 0; j < ARRAY_SIZE(hm2056_link_freqs); j++)
			if (bus_cfg.link_frequencies[i] == hm2056_link_freqs[j])
				ret = 0;
	if (ret)
		dev_err_probe(dev, ret, "no matching link frequency\n");

out_free:
	v4l2_fwnode_endpoint_free(&bus_cfg);

	return ret;
}

static int hm2056_detect(struct hm2056 *sensor)
{
	struct device *dev = sensor->sd.dev;
	u64 high, low;
	unsigned int id;
	int ret = 0;

	cci_read(sensor->regmap, HM2056_REG_CHIP_ID_H, &high, &ret);
	cci_read(sensor->regmap, HM2056_REG_CHIP_ID_L, &low, &ret);
	if (ret)
		return dev_err_probe(dev, ret, "reading the chip ID failed\n");

	id = high << 8 | low;
	if (id != HM2056_CHIP_ID)
		return dev_err_probe(dev, -ENODEV, "unexpected chip ID 0x%x\n",
				     id);

	return 0;
}

static int hm2056_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct hm2056 *sensor;
	int ret;

	ret = hm2056_check_hwcfg(dev);
	if (ret)
		return ret;

	sensor = devm_kzalloc(dev, sizeof(*sensor), GFP_KERNEL);
	if (!sensor)
		return -ENOMEM;

	sensor->mode = &hm2056_modes[0];

	sensor->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(sensor->reset))
		return dev_err_probe(dev, PTR_ERR(sensor->reset),
				     "getting the reset GPIO failed\n");

	sensor->powerdown = devm_gpiod_get_optional(dev, "powerdown",
						    GPIOD_OUT_HIGH);
	if (IS_ERR(sensor->powerdown))
		return dev_err_probe(dev, PTR_ERR(sensor->powerdown),
				     "getting the powerdown GPIO failed\n");

	sensor->regmap = devm_cci_regmap_init_i2c(client, 16);
	if (IS_ERR(sensor->regmap))
		return PTR_ERR(sensor->regmap);

	v4l2_i2c_subdev_init(&sensor->sd, client, &hm2056_ops);
	sensor->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sensor->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	sensor->pad.flags = MEDIA_PAD_FL_SOURCE;

	hm2056_power_on(dev);

	ret = hm2056_detect(sensor);
	if (ret)
		goto error_power;

	ret = hm2056_init_controls(sensor);
	if (ret)
		goto error_handler;

	ret = media_entity_pads_init(&sensor->sd.entity, 1, &sensor->pad);
	if (ret)
		goto error_handler;

	sensor->sd.state_lock = sensor->handler.lock;
	ret = v4l2_subdev_init_finalize(&sensor->sd);
	if (ret)
		goto error_entity;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);

	ret = v4l2_async_register_subdev_sensor(&sensor->sd);
	if (ret)
		goto error_pm;

	pm_runtime_idle(dev);

	return 0;

error_pm:
	pm_runtime_disable(dev);
	pm_runtime_set_suspended(dev);
	v4l2_subdev_cleanup(&sensor->sd);
error_entity:
	media_entity_cleanup(&sensor->sd.entity);
error_handler:
	v4l2_ctrl_handler_free(&sensor->handler);
error_power:
	hm2056_power_off(dev);

	return ret;
}

static void hm2056_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct hm2056 *sensor = to_hm2056(sd);

	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&sensor->handler);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev)) {
		hm2056_power_off(&client->dev);
		pm_runtime_set_suspended(&client->dev);
	}
}

static DEFINE_RUNTIME_DEV_PM_OPS(hm2056_pm_ops, hm2056_power_off,
				 hm2056_power_on, NULL);

static const struct acpi_device_id hm2056_acpi_match[] = {
	{ "HIMX2056" },
	{ }
};
MODULE_DEVICE_TABLE(acpi, hm2056_acpi_match);

static struct i2c_driver hm2056_driver = {
	.driver = {
		.name = "hm2056",
		.pm = pm_sleep_ptr(&hm2056_pm_ops),
		.acpi_match_table = hm2056_acpi_match,
	},
	.probe_new = hm2056_probe,
	.remove = hm2056_remove,
};
module_i2c_driver(hm2056_driver);

/*
 * atomisp switches the sensor clock off for a moment to set its rate. A sensor
 * that is being probed at that time does not answer.
 */
MODULE_SOFTDEP("pre: intel-gfx-isp atomisp");

MODULE_DESCRIPTION("Himax HM2056 camera sensor driver");
MODULE_LICENSE("GPL");
