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
#ifndef _UVCD_UTILS_H_
#define _UVCD_UTILS_H_

int32_t xioctl(int32_t fh, int32_t request, void *arg);
void recv_request_parameter(struct control_transfer *tsf);
void protocol_stall(struct control_transfer *tsf, __u8 dir);
void stall_with_error(struct control_transfer *tsf, __u8 err, __u8 dir);
void send_response(void *data, int len);
void get_ctrl_attr(__u32 id, struct ctl_t *ctrl);
int32_t set_ctrl_curr(uint32_t id, int32_t value);
void video_status_change(struct status_packet_header *packet, int size);
uint8_t validate_parameter(struct control_transfer *tsf, struct ctl_t *pctl);
void handle_get_request(struct ctl_t *pctl, struct control_transfer *tsf);

#endif

