/*
 * Copyright (c) 2021 Realtek Semiconductor Corp. All rights reserved.
 *
 * SPDX-License-Identifier: LicenseRef-Realtek-Proprietary
 *
 * This software component is confidential and proprietary to Realtek
 * Semiconductor Corp. Disclosure, reproduction, redistribution, in whole
 * or in part, of this work and its derivatives without express permission
 * is prohibited.
 */
#include "uvcd.h"

/* 4.2.2.3.2 Table 4-31 Brightness Control */
static struct ctl_t ctl_brightness = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS
		| CONTROL_ATTR_SIGNED,
	.len = CONTROL_LEN_2
};

static void set_brightness(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_BRIGHTNESS, ctl->attr.last);
}

/* 4.2.2.3.3 Table 4-32 Contrast Control */
static struct ctl_t ctl_contrast = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_2
};

static void set_contrast(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_CONTRAST, ctl->attr.last);
}

/* 4.2.2.3.6 Table 4-35 Power Line Frequency Control */
static struct ctl_t ctl_pwr_frequency = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_1
};

static void set_pwr_frequency(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
#ifndef CONFIG_UVC_15
	/*uvc 1.1 not support auto mode, so treat disable as auto */
	if (!ctl->attr.last) {
		set_ctrl_curr(RTS_ISP_CTRL_ID_PWR_FREQUENCY,
				V4L2_CID_POWER_LINE_FREQUENCY_AUTO);
		return;
	}
#endif
	set_ctrl_curr(RTS_ISP_CTRL_ID_PWR_FREQUENCY, ctl->attr.last);
}

/* 4.2.2.3.7 Table 4-36 Hue Control*/
static struct ctl_t ctl_hue = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS
		| CONTROL_ATTR_SIGNED,
	.len = CONTROL_LEN_2
};

static void set_hue(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_HUE, ctl->attr.last);
}

/* 4.2.2.3.9 Table 4-38 Saturation Control */
static struct ctl_t ctl_saturation = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_2
};

static void set_saturation(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_SATURATION, ctl->attr.last);
}

/* 4.2.2.3.10 Table 4-39 Sharpness Control */
static struct ctl_t ctl_sharpness = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_2
};

static void set_sharpness(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_SHARPNESS, ctl->attr.last);
}

/* 4.2.2.3.11 Table 4-40 Gamma Control */
static struct ctl_t ctl_gamma = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_2
};

static void set_gamma(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_GAMMA, ctl->attr.last);
}

/* 4.2.2.3.12 Table 4-41 White Balance Temperature Control */
static struct ctl_t ctl_wb_temperature = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET
		| UVC_CONTROL_CAP_DISABLED | UVC_CONTROL_CAP_AUTOUPDATE,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_2
};

static void set_wb_temperature(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		if (ctl->info & UVC_CONTROL_CAP_DISABLED) {
			RTS_WARNING("awb mode, disable manual setting");
			stall_with_error(tsf, VC_ERR_WRONG_STATE, 1);
		} else {
			recv_request_parameter(tsf);
		}

		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_WB_TEMPERATURE, ctl->attr.last);
}

/* 4.2.2.3.13 Table 4-42 White Balance Temperature, Auto Control */
static struct ctl_t ctl_wb_auto = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_1
};

static void set_wb_auto(struct ctl_t *ctl, struct control_transfer *tsf)
{
	union request_param *param = (union request_param *)&tsf->urd.data;

	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if ((param->u8 != 0) && (param->u8 != 1)) {
		RTS_WARNING("awb mode param can only be 0/1");
		stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
		return;
	}

	if (param->u8 == (__u8)ctl->attr.last)
		return;

	set_ctrl_curr(RTS_ISP_CTRL_ID_AWB_CTRL, param->u8);
	ctl->attr.last = param->u8;

	if (param->u8 == 1) {
		ctl_wb_temperature.info |= (UVC_CONTROL_CAP_DISABLED);
	} else {
		ctl_wb_temperature.info &= ~(UVC_CONTROL_CAP_DISABLED);
		set_ctrl_curr(RTS_ISP_CTRL_ID_WB_TEMPERATURE,
			ctl_wb_temperature.attr.last);
	}

	VC_STATUS_CHANGE(ENT_ID_PROCESSING_UNIT,
		UVC_PU_WHITE_BALANCE_TEMPERATURE_CONTROL,
		STS_PKT_ATTR_INFO_CHANGE,
		&(ctl_wb_temperature.info), 1);
}

void get_pu_ctrls_attr(void)
{
	get_ctrl_attr(RTS_ISP_CTRL_ID_BRIGHTNESS,     &ctl_brightness);
	get_ctrl_attr(RTS_ISP_CTRL_ID_CONTRAST,       &ctl_contrast);
	get_ctrl_attr(RTS_ISP_CTRL_ID_SATURATION,     &ctl_saturation);
	get_ctrl_attr(RTS_ISP_CTRL_ID_SHARPNESS,      &ctl_sharpness);
	get_ctrl_attr(RTS_ISP_CTRL_ID_GAMMA,          &ctl_gamma);
	get_ctrl_attr(RTS_ISP_CTRL_ID_AWB_CTRL,       &ctl_wb_auto);
	get_ctrl_attr(RTS_ISP_CTRL_ID_WB_TEMPERATURE, &ctl_wb_temperature);
	get_ctrl_attr(RTS_ISP_CTRL_ID_PWR_FREQUENCY,  &ctl_pwr_frequency);
	get_ctrl_attr(RTS_ISP_CTRL_ID_HUE,            &ctl_hue);
}
void init_pu_ctrls_attr(void)
{
	set_ctrl_curr(RTS_ISP_CTRL_ID_PWR_FREQUENCY,
			V4L2_CID_POWER_LINE_FREQUENCY_AUTO);
}

/* A.9.5. Table A-13 Processing Unit Control Selectors */
struct vc_ctrl_handler pu_handlers[PU_MAX_CONTROL + 1] = {
	VC_CTRL_HANDLER(UVC_PU_BRIGHTNESS_CONTROL,
			"Brightness",
			&ctl_brightness, set_brightness, 0),
	VC_CTRL_HANDLER(UVC_PU_CONTRAST_CONTROL,
			"Contrast",
			&ctl_contrast, set_contrast, 1),
	VC_CTRL_HANDLER(UVC_PU_HUE_CONTROL,
			"Hue",
			&ctl_hue, set_hue, 2),
	VC_CTRL_HANDLER(UVC_PU_SATURATION_CONTROL,
			"Saturation",
			&ctl_saturation, set_saturation, 3),
	VC_CTRL_HANDLER(UVC_PU_SHARPNESS_CONTROL,
			"Sharpness",
			&ctl_sharpness, set_sharpness, 4),
	VC_CTRL_HANDLER(UVC_PU_GAMMA_CONTROL,
			"Gamma",
			&ctl_gamma, set_gamma, 5),
	VC_CTRL_HANDLER(UVC_PU_WHITE_BALANCE_TEMPERATURE_CONTROL,
			"White Balance Temperature",
			&ctl_wb_temperature, set_wb_temperature, 6),
	VC_CTRL_HANDLER(UVC_PU_WHITE_BALANCE_COMPONENT_CONTROL,
			"White Balance Component",      NULL, NULL, 7),
	VC_CTRL_HANDLER(UVC_PU_BACKLIGHT_COMPENSATION_CONTROL,
			"Backlight Compensation",       NULL, NULL, 8),
	VC_CTRL_HANDLER(UVC_PU_GAIN_CONTROL,
			"Gain",                         NULL, NULL, 9),
	VC_CTRL_HANDLER(UVC_PU_POWER_LINE_FREQUENCY_CONTROL,
			"Power Line Frequency",
			&ctl_pwr_frequency, set_pwr_frequency, 10),
	VC_CTRL_HANDLER(UVC_PU_HUE_AUTO_CONTROL,
			"Auto-Hue",                     NULL, NULL, 11),
	VC_CTRL_HANDLER(UVC_PU_WHITE_BALANCE_TEMPERATURE_AUTO_CONTROL,
			"Auto White Balance Temperature",
			&ctl_wb_auto, set_wb_auto, 12),
	VC_CTRL_HANDLER(UVC_PU_WHITE_BALANCE_COMPONENT_AUTO_CONTROL,
			"Auto White Balance Component", NULL, NULL, 13),
	VC_CTRL_HANDLER(UVC_PU_DIGITAL_MULTIPLIER_CONTROL,
			"Digital Multiplier",           NULL, NULL, 14),
	VC_CTRL_HANDLER(UVC_PU_DIGITAL_MULTIPLIER_LIMIT_CONTROL,
			"Digital Multiplier Limit",     NULL, NULL, 15),
	VC_CTRL_HANDLER(UVC_PU_ANALOG_VIDEO_STANDARD_CONTROL,
			"Analog Video Standard",        NULL, NULL, 16),
	VC_CTRL_HANDLER(UVC_PU_ANALOG_LOCK_STATUS_CONTROL,
			"Analog Video Lock Status",     NULL, NULL, 17),
#ifdef CONFIG_UVC_15
	VC_CTRL_HANDLER(UVC_PU_CONTRAST_AUTO_CONTROL,
			"Auto-Contrast",                NULL, NULL, 18),
#endif
};

