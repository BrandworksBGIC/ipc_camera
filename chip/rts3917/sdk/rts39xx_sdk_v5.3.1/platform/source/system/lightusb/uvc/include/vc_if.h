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
#ifndef _UVCD_VC_IF_H_
#define _UVCD_VC_IF_H_

#define VCIF_MAX_CONTROL	(0x02)

extern struct vc_ctrl_handler vcif_handlers[VCIF_MAX_CONTROL + 1];
void update_error_code(__u8 err);
#endif

