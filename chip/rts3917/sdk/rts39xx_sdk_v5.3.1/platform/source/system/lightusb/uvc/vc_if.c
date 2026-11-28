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

/* 4.2.1.2 Table 4-7 Request Error Code Control */
static struct ctl_t vc_ctl_error_code = {
	.info = UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_GET_CUR,
	.len = CONTROL_LEN_1,
	.auto_recovery = 1,
};

void update_error_code(__u8 err)
{
	vc_ctl_error_code.attr.last = err;
}

/* A.9.1. Table A-9 VideoControl Interface Control Selectors */
struct vc_ctrl_handler vcif_handlers[VCIF_MAX_CONTROL + 1] = {
	VC_CTRL_HANDLER(UVC_VC_VIDEO_POWER_MODE_CONTROL,
			"Power Mode",         NULL,               NULL, 0),
	VC_CTRL_HANDLER(UVC_VC_REQUEST_ERROR_CODE_CONTROL,
			"Request Error Code", &vc_ctl_error_code, NULL, 1),
};

