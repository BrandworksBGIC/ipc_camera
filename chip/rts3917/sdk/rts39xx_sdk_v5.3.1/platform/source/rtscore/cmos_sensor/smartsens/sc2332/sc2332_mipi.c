/*
 * Realtek Semiconductor Corp.
 * Copyright (C) 2017 Yinna Liu <yinna_liu@realsil.com.cn>
 */

#include <stdio.h>
#include <rts_isp_sensor.h>

/* #define DEBUG */
#ifdef DEBUG
#define debug(fmt, ...) printf(fmt, ##__VA_ARGS__)
#else
#define debug(fmt, ...)
#endif

#define SUPPORTED_ISP_NUM 1

#define ARRAY_SIZE(array) (sizeof(array) / sizeof(array[0]))
#define abs(x) ((x) >= 0 ? (x) : -(x))

struct fps_info {
	uint16_t fps;
	uint16_t hts;
	uint32_t clk;
};

struct sc2332_status {
	float exp_step;
	float last_exposure;
	uint16_t cur_fps;
	uint16_t min_vts;
};

struct sc2332_gain {
	uint16_t dgain;
	uint8_t fine_gain;
	float total_gain;
};
static struct sc2332_status g_status[SUPPORTED_ISP_NUM];

static const struct fps_info g_sc2332_fps_info[] = {
	{30, 2100, 75600000},
};

static struct rts_isp_i2c_reg g_sc2332_i2c_init_regs[] = {
	{0x0103, 0x01},
	{0x0100, 0x00},
	{0x36e9, 0x80},
	{0x36f9, 0x80},
	{0x301c, 0x78},
	{0x3208, 0x07},
	{0x3209, 0x80},
	{0x320a, 0x04},
	{0x320b, 0x38},
	{0x320c, 0x08},
	{0x320d, 0x34},
	{0x320e, 0x04},
	{0x320f, 0xb0},
	{0x3214, 0x11},
	{0x3215, 0x11},
	{0x3253, 0x0c},
	{0x3274, 0x09},
	{0x3301, 0x05},
	{0x3304, 0x68},
	{0x3306, 0x40},
	{0x330b, 0xc6},
	{0x331c, 0x01},
	{0x331e, 0x61},
	{0x3333, 0x10},
	{0x3364, 0x17},
	{0x3391, 0x18},
	{0x3392, 0x38},
	{0x3393, 0x08},
	{0x3394, 0x0b},
	{0x3395, 0x50},
	{0x3620, 0x88},
	{0x3622, 0x06},
	{0x3630, 0xf8},
	{0x3634, 0x94},
	{0x3637, 0x16},
	{0x363a, 0x1f},
	{0x3670, 0x1c},
	{0x3677, 0x84},
	{0x3678, 0x86},
	{0x3679, 0x8d},
	{0x367e, 0x18},
	{0x367f, 0x38},
	{0x3690, 0x53},
	{0x3691, 0x63},
	{0x3692, 0x63},
	{0x369c, 0x08},
	{0x369d, 0x38},
	{0x36a4, 0x08},
	{0x36a5, 0x18},
	{0x36a8, 0x08},
	{0x36a9, 0x28},
	{0x36aa, 0x2a},
	{0x36ea, 0x39},
	{0x36ed, 0x34},
	{0x36fa, 0x2b},
	{0x36fc, 0x10},
	{0x36fd, 0x34},
	{0x3e01, 0x95},
	{0x3e02, 0x60},
	{0x3e03, 0x0b},
	{0x3e08, 0x03},
	{0x3e09, 0x20},
	{0x3e1b, 0x15},
	{0x3f03, 0x03},
	{0x3209, 0x88},
	{0x320b, 0x40},
	{0x3205, 0x8b},
	{0x3207, 0x43},
	{0x3211, 0x02},
	{0x3213, 0x02},
	{0x36e9, 0x21},
	{0x36f9, 0x38},
	{0x0100, 0x01},
	{0x330e, 0x38},
	{0x4509, 0x20},
	{0x4819, 0x05},
	{0x481b, 0x03},
	{0x481d, 0x0a},
	{0x481f, 0x02},
	{0x4821, 0x08},
	{0x4823, 0x03},
	{0x4825, 0x02},
	{0x4827, 0x03},
	{0x4829, 0x04},
	{0x578a, 0x30},
	{0x578b, 0x30},
	{0x5793, 0x18},
	{0x5794, 0x10},
	{0x3393, 0x0a},
	{0x3394, 0x10},
	{0x3630, 0xd8},
	{0x3634, 0x44},
	{0x3679, 0x8b},
};
static struct sc2332_gain gain_mapping[] = {
	{0x0300, 0x20, 1.000},
	{0x0300, 0x21, 1.031},
	{0x0300, 0x22, 1.063},
	{0x0300, 0x23, 1.094},
	{0x0300, 0x24, 1.125},
	{0x0300, 0x25, 1.156},
	{0x0300, 0x26, 1.188},
	{0x0300, 0x27, 1.219},
	{0x0300, 0x28, 1.250},
	{0x0300, 0x29, 1.281},
	{0x0300, 0x2a, 1.313},
	{0x0300, 0x2b, 1.344},
	{0x0300, 0x2c, 1.375},
	{0x0300, 0x2d, 1.406},
	{0x0300, 0x2e, 1.438},
	{0x0300, 0x2f, 1.469},
	{0x0300, 0x30, 1.500},
	{0x0300, 0x31, 1.531},
	{0x0300, 0x32, 1.563},
	{0x0300, 0x33, 1.594},
	{0x0300, 0x34, 1.625},
	{0x0300, 0x35, 1.656},
	{0x0300, 0x36, 1.688},
	{0x0300, 0x37, 1.719},
	{0x0300, 0x38, 1.750},
	{0x0300, 0x39, 1.781},
	{0x0300, 0x3a, 1.813},
	{0x0300, 0x3b, 1.844},
	{0x0300, 0x3c, 1.875},
	{0x0300, 0x3d, 1.906},
	{0x0300, 0x3e, 1.938},
	{0x0300, 0x3f, 1.969},
	{0x0700, 0x20, 2.000},
	{0x0700, 0x21, 2.063},
	{0x0700, 0x22, 2.125},
	{0x0700, 0x23, 2.188},
	{0x0700, 0x24, 2.250},
	{0x0700, 0x25, 2.313},
	{0x0700, 0x26, 2.375},
	{0x0700, 0x27, 2.438},
	{0x0700, 0x28, 2.500},
	{0x0700, 0x29, 2.563},
	{0x0700, 0x2a, 2.625},
	{0x0700, 0x2b, 2.688},
	{0x0700, 0x2c, 2.750},
	{0x0700, 0x2d, 2.813},
	{0x0700, 0x2e, 2.875},
	{0x0700, 0x2f, 2.938},
	{0x0700, 0x30, 3.000},
	{0x0700, 0x31, 3.063},
	{0x0700, 0x32, 3.125},
	{0x0700, 0x33, 3.188},
	{0x0700, 0x34, 3.250},
	{0x0700, 0x35, 3.313},
	{0x0700, 0x36, 3.375},
	{0x0700, 0x37, 3.438},
	{0x0700, 0x38, 3.500},
	{0x0700, 0x39, 3.563},
	{0x0700, 0x3a, 3.625},
	{0x0700, 0x3b, 3.688},
	{0x0700, 0x3c, 3.750},
	{0x0700, 0x3d, 3.813},
	{0x0700, 0x3e, 3.875},
	{0x0700, 0x3f, 3.938},
	{0x0f00, 0x20, 4.000},
	{0x0f00, 0x21, 4.125},
	{0x0f00, 0x22, 4.250},
	{0x0f00, 0x23, 4.375},
	{0x0f00, 0x24, 4.500},
	{0x0f00, 0x25, 4.625},
	{0x0f00, 0x26, 4.750},
	{0x0f00, 0x27, 4.875},
	{0x0f00, 0x28, 5.000},
	{0x0f00, 0x29, 5.125},
	{0x0f00, 0x2a, 5.250},
	{0x0f00, 0x2b, 5.375},
	{0x0f00, 0x2c, 5.500},
	{0x0f00, 0x2d, 5.625},
	{0x0f00, 0x2e, 5.750},
	{0x0f00, 0x2f, 5.875},
	{0x0f00, 0x30, 6.000},
	{0x0f00, 0x31, 6.125},
	{0x0f00, 0x32, 6.250},
	{0x0f00, 0x33, 6.375},
	{0x0f00, 0x34, 6.500},
	{0x0f00, 0x35, 6.625},
	{0x0f00, 0x36, 6.750},
	{0x0f00, 0x37, 6.875},
	{0x0f00, 0x38, 7.000},
	{0x0f00, 0x39, 7.125},
	{0x0f00, 0x3a, 7.250},
	{0x0f00, 0x3b, 7.375},
	{0x0f00, 0x3c, 7.500},
	{0x0f00, 0x3d, 7.625},
	{0x0f00, 0x3e, 7.750},
	{0x0f00, 0x3f, 7.875},
	{0x1f00, 0x20, 8.000},
	{0x1f00, 0x21, 8.250},
	{0x1f00, 0x22, 8.500},
	{0x1f00, 0x23, 8.750},
	{0x1f00, 0x24, 9.000},
	{0x1f00, 0x25, 9.250},
	{0x1f00, 0x26, 9.500},
	{0x1f00, 0x27, 9.750},
	{0x1f00, 0x28, 10.000},
	{0x1f00, 0x29, 10.250},
	{0x1f00, 0x2a, 10.500},
	{0x1f00, 0x2b, 10.750},
	{0x1f00, 0x2c, 11.000},
	{0x1f00, 0x2d, 11.250},
	{0x1f00, 0x2e, 11.500},
	{0x1f00, 0x2f, 11.750},
	{0x1f00, 0x30, 12.000},
	{0x1f00, 0x31, 12.250},
	{0x1f00, 0x32, 12.500},
	{0x1f00, 0x33, 12.750},
	{0x1f00, 0x34, 13.000},
	{0x1f00, 0x35, 13.250},
	{0x1f00, 0x36, 13.500},
	{0x1f00, 0x37, 13.750},
	{0x1f00, 0x38, 14.000},
	{0x1f00, 0x39, 14.250},
	{0x1f00, 0x3a, 14.500},
	{0x1f00, 0x3b, 14.750},
	{0x1f00, 0x3c, 15.000},
	{0x1f00, 0x3d, 15.250},
	{0x1f00, 0x3e, 15.500},
	{0x1f00, 0x3f, 15.750},

};

static int sc2332_get_info(uint32_t isp_id, struct rts_isp_sensor_info *info)
{
	int i;
	struct rts_isp_snr_pwr *up = &info->power_up;
	struct rts_isp_snr_pwr *down = &info->power_down;

	if (isp_id >= SUPPORTED_ISP_NUM || !info)
		return -RTS_ISP_EINVAL;

	info->modes.mode[0].hdr = RTS_ISP_HDR_NONE;
	info->modes.mode[0].size.w = 1920;
	info->modes.mode[0].size.h = 1080;
	info->modes.mode[0].fps = g_sc2332_fps_info[0].fps;
	info->modes.num = 1;

	info->i2c.i2c_id = 0x30;
	info->i2c.addr_len = 2;
	info->i2c.data_len = 1;

	i = 0;
	set_power_item(&up->items[i++], SNR_PWDN_GPIO, GPIO_LOW, 0);
	set_power_item(&up->items[i++], SNR_RST_GPIO, GPIO_LOW, 0);
	set_power_item(&up->items[i++], SNR_IO_POWER, PWR_1V8, 10000);
	set_power_item(&up->items[i++], SNR_ANALOG_POWER, PWR_2V8, 10000);
	set_power_item(&up->items[i++], SNR_CORE_POWER, PWR_1V5, 10000);
	set_power_item(&up->items[i++], SNR_RST_GPIO, GPIO_HIGH, 6000);
	set_power_item(&up->items[i++], SNR_PWDN_GPIO, GPIO_HIGH, 2000);
	set_power_item(&up->items[i++], SNR_HCLK, CLK_24M, 5000);
	up->num = i;
	i = 0;
	set_power_item(&down->items[i++], SNR_RST_GPIO, 0, 0);
	set_power_item(&down->items[i++], SNR_HCLK, 0, 0);
	set_power_item(&down->items[i++], SNR_IO_POWER, 0, 0);
	set_power_item(&down->items[i++], SNR_CORE_POWER, 0, 0);
	set_power_item(&down->items[i++], SNR_ANALOG_POWER, 0, 0);
	down->num = i;

	return RTS_ISP_OK;
}

static const struct fps_info *sc2332_get_fps_info(uint16_t fps)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(g_sc2332_fps_info); i++)
		if (fps == g_sc2332_fps_info[i].fps)
			break;
	if (i == ARRAY_SIZE(g_sc2332_fps_info))
		return NULL;

	return &g_sc2332_fps_info[i];
}

static int sc2332_get_init_info(uint32_t isp_id,
				const struct rts_isp_sensor_mode *mode,
			       struct rts_isp_sensor_init_info *info)
{
	const struct fps_info *fps_info;
	struct sc2332_status *status;

	if (isp_id >= SUPPORTED_ISP_NUM || !info)
		return -RTS_ISP_EINVAL;

	debug("sc2332 get fps %.1f init info\n", mode->fps);

	status = &g_status[isp_id];
	fps_info = sc2332_get_fps_info(mode->fps);
	if (!fps_info)
		return -RTS_ISP_EINVAL;

	debug("fps: %u, pclk: %u, clk_div: %u, hts: %u\n",
	      fps_info->fps, fps_info->clk, fps_info->clk_div, fps_info->hts);

	set_init_i2c_regs(info->sensor_regs[0], g_sc2332_i2c_init_regs, 0);

	info->interface.interface = SNR_INTERFACE_MIPI;
	info->interface.mipi.lanes = (MIPI_LANE0 | MIPI_LANE1);
	info->interface.mipi.hs_term = 4;
	info->interface.type = RAW_SENSOR;
	info->interface.bit_depth = SNR_10BIT;

	info->size.w = 1928;
	info->size.h = 1088;
	info->start.x = 2;
	info->start.y = 1;

	info->hts = fps_info->hts;
	info->pclk = fps_info->clk;
	info->min_vts = status->min_vts = 1200;
	info->max_vts = 65535;

	status->exp_step = 1e6 * info->hts / info->pclk; /* us */
	status->cur_fps = mode->fps;

	return RTS_ISP_OK;
}

static int sc2332_start(uint32_t isp_id)
{
	struct sc2332_status *status;

	if (isp_id >= SUPPORTED_ISP_NUM)
		return -RTS_ISP_EINVAL;

	status = &g_status[isp_id];

	status->last_exposure = 0;

	return RTS_ISP_OK;
}

static uint16_t get_sensor_gain_reg(float fgain)
{
	uint16_t reg_value = 0;
	int i;

	if (fgain >= 15.750)
		reg_value = 0x1f3f;
	else {
		for (i = 0; i < ((ARRAY_SIZE(gain_mapping)) - 1); i++) {
			if ((gain_mapping[i].total_gain <= fgain) &&
			(fgain < gain_mapping[i + 1].total_gain)) {
				reg_value = (uint16_t)(gain_mapping[i].dgain) |
					     (gain_mapping[i].fine_gain);
				break;
			}
		}
	}
	return reg_value;
}

static float get_sensor_real_gain(uint16_t reg_value)
{
	float gain = 0.0;
	int i;

	if ((reg_value == 0x1f3f))
		gain = 15.750;
	else {
		for (i = 0; i < ((ARRAY_SIZE(gain_mapping)) - 1); i++) {
			if (reg_value == (gain_mapping[i].dgain |
				gain_mapping[i].fine_gain)) {
				gain = gain_mapping[i].total_gain;
				break;
			}
		}
	}
	return gain;
}

static int sc2332_get_tuned_again(uint32_t isp_id,
				  float again[RTS_ISP_HDR_CHAN_MAX])
{
	int gain_reg;

	if (isp_id >= SUPPORTED_ISP_NUM || !again)
		return -RTS_ISP_EINVAL;

	gain_reg = get_sensor_gain_reg(again[0]);
	again[0] = get_sensor_real_gain(gain_reg);

	return RTS_ISP_OK;
}

static int sc2332_get_tuned_dgain(uint32_t isp_id,
				  float dgain[RTS_ISP_HDR_CHAN_MAX])
{
	if (isp_id >= SUPPORTED_ISP_NUM || !dgain)
		return -RTS_ISP_EINVAL;

	dgain[0] = 1.0f;

	return RTS_ISP_OK;
}

static int sc2332_get_exposure_gain_info(uint32_t isp_id,
					const struct rts_isp_sensor_exp_gain *exp_gain,
					struct rts_isp_sync_regs *regs)
{
	int i;
	int exp_set;
	uint16_t total_line;
	uint16_t gain_reg;
	uint32_t exp_reg_value;
	float gain;
	struct sc2332_status *status;
	struct rts_isp_sync_reg *reg;

	if (isp_id >= SUPPORTED_ISP_NUM || !exp_gain || !regs)
		return -RTS_ISP_EINVAL;

	status = &g_status[isp_id];
	gain = exp_gain->analog_gain[0] * exp_gain->digital_gain[0];
	gain_reg = get_sensor_gain_reg(gain);
	total_line = exp_gain->vts;
	total_line = (total_line + 1) / 2 * 2;
	reg = regs->reg;

	i = 0;
	exp_set = abs(status->last_exposure - exp_gain->exposure[0]) > 0.001f;
	if (exp_set) {
		exp_reg_value = 2.0 * exp_gain->exposure[0] / status->exp_step +
				0.5f;
		exp_reg_value *= 16;
		set_sync_i2c(&reg[i++], 0x3e00, exp_reg_value >> 16);
		set_sync_i2c(&reg[i++], 0x3e01, (exp_reg_value & 0xff00) >> 8);
		set_sync_i2c(&reg[i++], 0x3e02, exp_reg_value & 0xff);
		status->last_exposure = exp_gain->exposure[0];
	}
	set_sync_i2c(&reg[i++], 0x320e, (total_line >> 8));
	set_sync_i2c(&reg[i++], 0x320f, (total_line & 0xff));
	set_sync_i2c(&reg[i++], 0x3e08, (gain_reg >> 8));
	set_sync_i2c(&reg[i++], 0x3e09, (gain_reg & 0xff));

	regs->num = i;

	return RTS_ISP_OK;
}

static int sc2332_get_mirror_flip(uint32_t isp_id,
				   const struct rts_isp_mirror_flip *mf_info,
				   struct rts_isp_sync_regs *regs)
{
	int i = 0;
	uint32_t val = 0;
	uint32_t val_2 = 0x02;
	struct rts_isp_sync_reg *reg;

	if (isp_id >= SUPPORTED_ISP_NUM || !mf_info || !regs)
		return -RTS_ISP_EINVAL;

	rts_isp_drop_frames(isp_id, 1);
	if (mf_info->mirror) {
		val |= 0x6;
		val_2 = 0x0;
	}
	if (mf_info->flip)
		val |= 0x60;
	reg = regs->reg;
	set_sync_i2c_mask(&reg[i++], 0x3221, val, 0x66);
	set_sync_i2c_mask(&reg[i++], 0x3211, val_2, 0x02);
	regs->num = i;

	return RTS_ISP_OK;
}

static int sc2332_check(uint32_t isp_id)
{
	int ret;
	int id;
	struct rts_isp_i2c_reg reg;


	reg.addr = 0x3107;
	ret = rts_isp_read_sensor_reg(isp_id, &reg);
	if (ret)
		return ret;

	id = reg.data << 8;

	reg.addr = 0x3108;
	ret = rts_isp_read_sensor_reg(isp_id, &reg);
	if (ret)
		return ret;

	id |= reg.data;

	if (id == 0xcb17)
		return RTS_ISP_OK;
	else
		return -RTS_ISP_EINVAL;
}


static const struct rts_isp_sensor_ops sc2332_ops = {
	.api_version = SENSOR_API_VERSION,
	.name = "sc2332",
	.get_info = sc2332_get_info,
	.get_init_info = sc2332_get_init_info,
	.start = sc2332_start,
	.get_tuned_again = sc2332_get_tuned_again,
	.get_tuned_dgain = sc2332_get_tuned_dgain,
	.get_exposure_gain_info = sc2332_get_exposure_gain_info,
	.get_mirror_flip = sc2332_get_mirror_flip,
	.check = sc2332_check,
};

RTS_ISP_DEFINE_SENSOR_PLUGIN(sc2332_ops)
