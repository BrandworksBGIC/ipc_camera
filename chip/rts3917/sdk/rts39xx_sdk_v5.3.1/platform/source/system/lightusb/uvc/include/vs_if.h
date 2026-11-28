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
#ifndef _UVCD_VS_IF_H_
#define _UVCD_VS_IF_H_

#define VSIF_MAX_CONTROL	(0x09)
#define FrameUnits		(10 * 1000 * 1000)	// 100ns per unit

int get_fps_bitmap(struct rts_isp_ability *ability);
extern struct vs_ctrl_handler vsif_handlers[VSIF_MAX_CONTROL + 1];
#endif

