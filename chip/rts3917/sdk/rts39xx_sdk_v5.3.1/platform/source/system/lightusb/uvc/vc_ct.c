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


/* 4.2.2.1.2 Table 4-10 Auto-Exposure Mode Control */
struct ctl_t ctl_exposure_mode = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_1
};

static inline int __bitcount(__u32 word)
{
	int count = 0;

	while (word) {
		++count;
		word = word & (word - 1);
	}

	return count;
}

static void set_exposure_mode(struct ctl_t *ctl, struct control_transfer *tsf)
{
	union request_param *param = (union request_param *)&tsf->urd.data;

	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (__bitcount(param->u8) != 1 || !(param->u8 & (__u8)ctl->attr.res)) {
		RTS_WARNING("%d is out of range", param->u8);
		stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
		return;
	}

	if (param->u8 == (__u8)ctl->attr.last)
		return;

	set_ctrl_curr(RTS_ISP_CTRL_ID_EXPOSURE_MODE,
		(param->u8 == CTL_AE_MODE_AUTO) ?
		RTS_ISP_AE_AUTO : RTS_ISP_AE_MANUAL);

	ctl->attr.last = param->u8;

	if (param->u8 == CTL_AE_MODE_MANUAL) {
		ctl_exposure_time.info &= ~(UVC_CONTROL_CAP_DISABLED |
			UVC_CONTROL_CAP_AUTOUPDATE);
		set_ctrl_curr(RTS_ISP_CTRL_ID_EXPOSURE_TIME,
			ctl_exposure_time.attr.last);
	} else {
		ctl_exposure_time.info |= (UVC_CONTROL_CAP_DISABLED |
			UVC_CONTROL_CAP_AUTOUPDATE);
	}

	VC_STATUS_CHANGE(ENT_ID_CAMERA_TERMINAL,
		UVC_CT_EXPOSURE_TIME_ABSOLUTE_CONTROL,
		STS_PKT_ATTR_INFO_CHANGE,
		&(ctl_exposure_time.info), 1);
}

/* 4.2.2.1.3 Table 4-11 Auto-Exposure Priority Control */
static struct ctl_t ctl_exposure_prio = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_1
};

static void set_exposure_prio(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		recv_request_parameter(tsf);
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_EXPOSURE_PRIORITY, ctl->attr.last);
}

/* 4.2.2.1.4 Table 4-12 Exposure Time (Absolute) Control */
struct ctl_t ctl_exposure_time = {
	.info = UVC_CONTROL_CAP_SET | UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_ALL_GET_OPS,
	.len = CONTROL_LEN_4,
};

static void set_exposure_time(struct ctl_t *ctl, struct control_transfer *tsf)
{
	if (tsf->setup_phase) {
		if (ctl->info & UVC_CONTROL_CAP_DISABLED) {
			RTS_WARNING("auto exposure mode, disable manual setting");
			stall_with_error(tsf, VC_ERR_WRONG_STATE, 1);
		} else {
			recv_request_parameter(tsf);
		}
		return;
	}

	if (validate_parameter(tsf, ctl))
		return;

	ctl->attr.last = ctl->attr.des;
	set_ctrl_curr(RTS_ISP_CTRL_ID_EXPOSURE_TIME, ctl->attr.last);
}

void init_ct_ctrls_attr(void)
{
	set_ctrl_curr(RTS_ISP_CTRL_ID_EXPOSURE_PRIORITY, 0);
}

void get_ct_ctrls_attr(void)
{
	get_ctrl_attr(RTS_ISP_CTRL_ID_EXPOSURE_MODE,     &ctl_exposure_mode);
	get_ctrl_attr(RTS_ISP_CTRL_ID_EXPOSURE_PRIORITY, &ctl_exposure_prio);
	get_ctrl_attr(RTS_ISP_CTRL_ID_EXPOSURE_TIME,     &ctl_exposure_time);
}

/* A.9.4. Table A-12 Camera Terminal Control Selectors */
struct vc_ctrl_handler ct_handlers[CT_MAX_CONTROL + 1] = {
	VC_CTRL_HANDLER(UVC_CT_SCANNING_MODE_CONTROL,
			"Scanning Mode",            NULL, NULL, 0),
	VC_CTRL_HANDLER(UVC_CT_AE_MODE_CONTROL,
			"Auto-Exposure Mode",
			&ctl_exposure_mode, set_exposure_mode, 1),
	VC_CTRL_HANDLER(UVC_CT_AE_PRIORITY_CONTROL,
			"Auto-Exposure Priority",
			&ctl_exposure_prio, set_exposure_prio, 2),
	VC_CTRL_HANDLER(UVC_CT_EXPOSURE_TIME_ABSOLUTE_CONTROL,
			"Exposure Time (Absolute)",
			&ctl_exposure_time, set_exposure_time, 3),
	VC_CTRL_HANDLER(UVC_CT_EXPOSURE_TIME_RELATIVE_CONTROL,
			"Exposure Time (Relative)", NULL, NULL, 4),
	VC_CTRL_HANDLER(UVC_CT_FOCUS_ABSOLUTE_CONTROL,
			"Focus (Absolute)",         NULL, NULL, 5),
	VC_CTRL_HANDLER(UVC_CT_FOCUS_RELATIVE_CONTROL,
			"Focus (Relative)",         NULL, NULL, 6),
	VC_CTRL_HANDLER(UVC_CT_IRIS_ABSOLUTE_CONTROL,
			"Iris (Absolute)",          NULL, NULL, 7),
	VC_CTRL_HANDLER(UVC_CT_IRIS_RELATIVE_CONTROL,
			"Iris (Relative)",          NULL, NULL, 8),
	VC_CTRL_HANDLER(UVC_CT_ZOOM_ABSOLUTE_CONTROL,
			"Zoom (Absolute)",          NULL, NULL, 9),
	VC_CTRL_HANDLER(UVC_CT_ZOOM_RELATIVE_CONTROL,
			"Zoom (Relative)",          NULL, NULL, 10),
	VC_CTRL_HANDLER(UVC_CT_PANTILT_ABSOLUTE_CONTROL,
			"PanTilt (Absolute)",       NULL, NULL, 11),
	VC_CTRL_HANDLER(UVC_CT_PANTILT_RELATIVE_CONTROL,
			"PanTilt (Relative)",       NULL, NULL, 12),
	VC_CTRL_HANDLER(UVC_CT_ROLL_ABSOLUTE_CONTROL,
			"Roll (Absolute)",          NULL, NULL, 13),
	VC_CTRL_HANDLER(UVC_CT_ROLL_RELATIVE_CONTROL,
			"Roll (Relative)",          NULL, NULL, 14),
	VC_CTRL_HANDLER(UVC_CT_FOCUS_AUTO_CONTROL,
			"Auto-Focus",               NULL, NULL, 17),
	VC_CTRL_HANDLER(UVC_CT_PRIVACY_CONTROL,
			"Privacy",		   NULL, NULL, 18),
#ifdef CONFIG_UVC_15
	VC_CTRL_HANDLER(UVC_CT_FOCUS_SIMPLE_CONTROL,
			"Focus Simple",             NULL, NULL, 19),
	VC_CTRL_HANDLER(UVC_CT_WINDOW_CONTROL,
			"Digital Window",           NULL, NULL, 20),
	VC_CTRL_HANDLER(UVC_CT_REGION_OF_INTEREST_CONTROL,
			"Region of Interest",       NULL, NULL, 21),
#endif
};

