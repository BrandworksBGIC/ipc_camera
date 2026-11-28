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
#ifndef _UVCD_VC_PU_H_
#define _UVCD_VC_PU_H_

#ifdef CONFIG_UVC_15
#define PU_MAX_CONTROL				(0x13)

#define UVC_PU_CONTRAST_AUTO_CONTROL		(0x13)
#else
#define PU_MAX_CONTROL				(0x12)
#endif

extern struct vc_ctrl_handler pu_handlers[PU_MAX_CONTROL + 1];
void get_pu_ctrls_attr(void);
void init_pu_ctrls_attr(void);
#endif

