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
#ifndef _UVCD_VC_CT_H_
#define _UVCD_VC_CT_H_

#ifdef CONFIG_UVC_15
#define CT_MAX_CONTROL				(0x14)

#define UVC_CT_FOCUS_SIMPLE_CONTROL		(0x12)
#define UVC_CT_WINDOW_CONTROL			(0x13)
#define UVC_CT_REGION_OF_INTEREST_CONTROL	(0x14)
#else
#define CT_MAX_CONTROL				(0x11)
#endif

extern struct ctl_t ctl_exposure_mode;
extern struct ctl_t ctl_exposure_time;
extern struct ctl_t ctl_absolute_roll;
extern struct vc_ctrl_handler ct_handlers[CT_MAX_CONTROL + 1];
void get_ct_ctrls_attr(void);
void init_ct_ctrls_attr(void);
#endif

