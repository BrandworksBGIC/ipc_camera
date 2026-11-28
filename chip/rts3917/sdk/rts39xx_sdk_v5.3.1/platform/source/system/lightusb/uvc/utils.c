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

#define V4L2_EVENT_DATA_LEN_MAX		64

static const char *entity_name(__u8 entity_id)
{
	struct entity_handler *ent_hdl = NULL;

	if (entity_id > UVC_MAX_ENTIRY)
		return NULL;

	ent_hdl = &entity_mapper[entity_id];
	if (!ent_hdl)
		return NULL;

	return ent_hdl->name;
}

static const char *cs_name(__u8 entity_id, __u8 cs_id)
{
	struct entity_handler *ent_hdl = NULL;
	struct vc_ctrl_handler *cs_hdl = NULL;

	if (entity_id > UVC_MAX_ENTIRY)
		return NULL;

	ent_hdl = &entity_mapper[entity_id];
	if (!ent_hdl)
		return NULL;

	if (cs_id > ent_hdl->max)
		return NULL;

	cs_hdl = &ent_hdl->cs_mapper[cs_id];
	if (!cs_hdl)
		return NULL;

	return cs_hdl->name;
}

int32_t xioctl(int32_t fh, int32_t request, void *arg)
{
	int32_t r;

	do {
		r = ioctl(fh, request, arg);
	} while (-1 == r && EINTR == errno);

	return r;
}

/* ACK setup phase, continue to receive request parameter */
void recv_request_parameter(struct control_transfer *tsf)
{
	struct uvc_request_data res = {
		.length = (tsf->setup.wLength <= V4L2_EVENT_DATA_LEN_MAX) ?
			tsf->setup.wLength : V4L2_EVENT_DATA_LEN_MAX,
		.dir = 1,
	};

	if (xioctl(g_uvcd->stream[0].out_fd,
		UVCIOC_SEND_RESPONSE, &res) == -1)
		RTS_ERR("fail to ack setup phase\n");
}

void protocol_stall(struct control_transfer *tsf, __u8 dir)
{
	struct uvc_request_data res = {
		.length = (tsf->setup.wLength <= V4L2_EVENT_DATA_LEN_MAX) ?
			tsf->setup.wLength : V4L2_EVENT_DATA_LEN_MAX,
		.dir = dir,
		.stall = 1,
	};

	if (!tsf->setup_phase)
		return;

	if (xioctl(g_uvcd->stream[0].out_fd,
		UVCIOC_SEND_RESPONSE, &res) == -1)
		RTS_ERR("fail to do protocol_stall\n");
}

void stall_with_error(struct control_transfer *tsf, __u8 err, __u8 dir)
{
	update_error_code(err);
	protocol_stall(tsf, dir);
}

void send_response(void *data, int len)
{
	struct uvc_request_data res = {0};

	if (len > UVC_MAX_REQUEST_SIZE) {
		RTS_ERR("%s invalid length\n", __func__);
		return;
	}
	res.length = len;
	memcpy(res.data, data, len);
	if (xioctl(g_uvcd->stream[0].out_fd,
		UVCIOC_SEND_RESPONSE, &res) == -1)
		RTS_ERR("fail to send ctrl response\n");
}

static void send_lock_response(struct control_transfer *tsf,
		struct ctl_t *pctl, void *data, int len)
{

	struct uvc_request_data res = {0};

	if (!len || len > UVC_MAX_REQUEST_SIZE) {
		RTS_ERR("%s invalid control length\n", __func__);
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
		return;
	}

	if (pctl->lock)
		pctl->lock();
	res.length = len;
	memcpy(res.data, data, len);
	if (pctl->unlock)
		pctl->unlock();

	if (xioctl(g_uvcd->stream[0].out_fd,
		UVCIOC_SEND_RESPONSE, &res) == -1)
		RTS_ERR("fail to send ctrl response\n");
}

void get_ctrl_attr(__u32 id, struct ctl_t *ctrl)
{
	int ret;
	struct rts_isp_control isp_ctrl = {0};

	ret = rts_av_get_isp_ctrl(id, &isp_ctrl);
	if (ret) {
		RTS_ERR("get isp ctrl %d fail, ret: %d\n", id, ret);
		return;
	}

	ctrl->attr.max  = isp_ctrl.maximum;
	ctrl->attr.min  = isp_ctrl.minimum;
	ctrl->attr.res  = isp_ctrl.step;
	ctrl->attr.des  = isp_ctrl.default_value;
	ctrl->attr.def  = isp_ctrl.default_value;
	ctrl->attr.last = isp_ctrl.current_value;

	/* special operations */
	switch (id) {
	case RTS_ISP_CTRL_ID_AWB_CTRL:
		/* awb.max may be 2 in some old version firmware, IPCSDK-7110 */
		ctrl->attr.max = 1;
		break;
	case RTS_ISP_CTRL_ID_PWR_FREQUENCY:
		/* set default pwr to auto,for 1.1 treat disable as auto */
#ifdef CONFIG_UVC_15
		ctrl->attr.des = ctrl->attr.def =
			V4L2_CID_POWER_LINE_FREQUENCY_AUTO;
#else
		ctrl->attr.des = ctrl->attr.def =
			V4L2_CID_POWER_LINE_FREQUENCY_DISABLED;
		if (ctrl->attr.last == V4L2_CID_POWER_LINE_FREQUENCY_AUTO)
			ctrl->attr.last =
				V4L2_CID_POWER_LINE_FREQUENCY_DISABLED;

		/* actually pwr USB2CV only recognize 0~2, IPCSDK-11745 */
		ctrl->attr.max = isp_ctrl.maximum > 2 ? 2 : isp_ctrl.maximum;
#endif
		break;
	case RTS_ISP_CTRL_ID_EXPOSURE_MODE:
		ctrl->attr.max = CTL_AE_MODE_AUTO;
		ctrl->attr.min = CTL_AE_MODE_MANUAL;
		ctrl->attr.res = CTL_AE_MODE_MANUAL | CTL_AE_MODE_AUTO;
		ctrl->attr.des = ctrl->attr.def = CTL_AE_MODE_AUTO;
		if (isp_ctrl.current_value == RTS_ISP_AE_AUTO) {
			ctrl->attr.last = CTL_AE_MODE_AUTO;
			ctl_exposure_time.info
				|= UVC_CONTROL_CAP_DISABLED |
				UVC_CONTROL_CAP_AUTOUPDATE;
		} else {
			ctrl->attr.last = CTL_AE_MODE_MANUAL;
			ctl_exposure_time.info
				&= ~(UVC_CONTROL_CAP_DISABLED |
				UVC_CONTROL_CAP_AUTOUPDATE);
		}
		break;
	}
}

int32_t set_ctrl_curr(uint32_t id, int32_t value)
{
	int32_t ret = 0;
	struct rts_isp_control ctrl;

	ret = rts_av_get_isp_ctrl(id, &ctrl);
	if (ret < 0) {
		RTS_ERR("get isp ctrl %d fail, ret: %d\n", id, ret);
		return ret;
	}

	ctrl.current_value = value;
	ret = rts_av_set_isp_ctrl(id, &ctrl);
	if (ret < 0) {
		RTS_ERR("set isp ctrl %d to %d fail, ret:%d\n",
				id, value, ret);
		return ret;
	}

	return 0;
}

void video_status_change(struct status_packet_header *packet, int size)
{
	struct uvc_request_data res = {0};

	if (g_uvcd == NULL)
		return;

	if (g_uvcd->stream == NULL)
		return;

	if (g_uvcd->stream[0].out_fd < 0)
		return;

	res.length = size;
	if (size <= UVC_MAX_REQUEST_SIZE) {
		memcpy(res.data, packet, size);
	} else {
		RTS_ERR("memcpy size = %d, fail to copy, %s, %d\n",
			size, __func__, __LINE__);
		return;
	}

	if (xioctl(g_uvcd->stream[0].out_fd,
		UVCIOC_SEND_RESPONSE_INT, &res) == -1)
		RTS_ERR("fail to notify video status change\n");
}

uint8_t validate_parameter(struct control_transfer *tsf,
	struct ctl_t *pctl)
{
	uint16_t len;
	uint16_t setlen;
	union request_param *param = (union request_param *)&tsf->urd.data;

	len = pctl->len;
	setlen = tsf->setup.wLength;

	if (pctl->info & UVC_CONTROL_CAP_DISABLED) {
		RTS_WARNING("disabled in auto mode");
		return -1;
	}

	if ((setlen > len) || (setlen == 0)) {
		RTS_WARNING("invalid request length %d", setlen);
		stall_with_error(tsf, VC_ERR_WRONG_STATE, 0);
		return -1;
	}

	if (len == 1) {
		if (pctl->opmask & CONTROL_ATTR_SIGNED) {
			if ((param->s8 > (__s8)pctl->attr.max) ||
				(param->s8 < (__s8)pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->s8);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->s8;
		} else {
			if ((param->u8 > (__u8)pctl->attr.max) ||
				(param->u8 < (__u8)pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->u8);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->u8;
		}
	} else if (len == 2) {
		if (pctl->opmask & CONTROL_ATTR_SIGNED) {
			if ((param->s16 > (__s16)pctl->attr.max) ||
				(param->s16 < (__s16)pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->s16);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->s16;
		} else {
			if ((param->u16 > (__u16)pctl->attr.max) ||
				(param->u16 < (__u16)pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->u16);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->u16;
		}
	} else {
		if (pctl->opmask & CONTROL_ATTR_SIGNED) {
			if ((param->s32 > (__s32)pctl->attr.max) ||
				(param->s32 < (__s32)pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->s32);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->s32;
		} else {
			if ((param->u32 > pctl->attr.max) ||
				(param->u32 < pctl->attr.min)) {
				RTS_WARNING("%d is out of range", param->u32);
				stall_with_error(tsf, VC_ERR_OUT_OF_RANGE, 0);
				return -1;
			}
			pctl->attr.des = param->u32;
		}
	}

	if (pctl->attr.des == pctl->attr.last)
		return -1;

	return 0;
}

static void send_number_response(struct control_transfer *tsf,
		__u64 data, int len)
{
	__u8 d8;
	__u16 d16;
	__u32 d32;
	__u64 d64;

	switch (len) {
	case 1:
		d8 = (__u8)data;
		send_response(&d8, 1);
		RTS_DEBUG("GET Response: %d(1 byte)", d8);
		break;
	case 2:
		d16 = (__u16)data;
		send_response(&d16, 2);
		RTS_DEBUG("GET Response: %d(2 bytes)", d16);
		break;
	case 4:
		d32 = (__u32)data;
		send_response(&d32, 4);
		RTS_DEBUG("GET Response: %d(4 bytes)", d32);
		break;
	case 8:
		d64 = data;
		send_response(&d64, 8);
		RTS_DEBUG("GET Response: %llu(8 bytes)\n", d64);
		break;
	default:
		RTS_WARNING("invalid ctrl length: %d", len);
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
	}
}

void handle_get_request(struct ctl_t *pctl, struct control_transfer *tsf)
{
	__u16 len;
	__u8 opmsk = pctl->opmask;
	__u16 getlen = tsf->setup.wLength;
	__u64 value = 0;
	__u32 addr = 0;

	if (!pctl->len && pctl->get_len)
		pctl->len = pctl->get_len(pctl);
	len = pctl->len;
	switch (tsf->setup.bRequest) {
	case UVC_GET_INFO:
		value = pctl->info;
		len = 1;
		break;
	case UVC_GET_LEN:
		value = pctl->len;
		len = getlen;		// for XU ctrls is 2
		break;
	case UVC_GET_CUR:
		if (!(opmsk & CONTROL_OP_GET_CUR)) {
			RTS_WARNING("%s(%d), %s(%d) not support GET_CUR",
				entity_name(tsf->entity), tsf->entity,
				cs_name(tsf->entity, tsf->cs), tsf->cs);
			stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
			return;
		}
		if (pctl->get_cur)
			len = pctl->get_cur(pctl, tsf);

		value = pctl->attr.last;
		break;
	case UVC_GET_MIN:
		if (!(opmsk & CONTROL_OP_GET_MIN)) {
			RTS_WARNING("%s(%d), %s(%d) not support GET_MIN",
				entity_name(tsf->entity), tsf->entity,
				cs_name(tsf->entity, tsf->cs), tsf->cs);
			stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
			return;
		}
		if (pctl->get_min)
			len = pctl->get_min(pctl, tsf);

		value = pctl->attr.min;
		break;
	case UVC_GET_MAX:
		if (!(opmsk & CONTROL_OP_GET_MAX)) {
			RTS_WARNING("%s(%d), %s(%d) not support GET_MAX",
				entity_name(tsf->entity), tsf->entity,
				cs_name(tsf->entity, tsf->cs), tsf->cs);
			stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
			return;
		}
		if (pctl->get_max)
			len = pctl->get_max(pctl, tsf);

		value = pctl->attr.max;
		break;
	case UVC_GET_RES:
		if (!(opmsk & CONTROL_OP_GET_RES)) {
			RTS_WARNING("%s(%d), %s(%d) not support GET_RES",
				entity_name(tsf->entity), tsf->entity,
				cs_name(tsf->entity, tsf->cs), tsf->cs);
			stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
			return;
		}
		if (pctl->get_res)
			len = pctl->get_res(pctl, tsf);

		value = pctl->attr.res;
		break;
	case UVC_GET_DEF:
		if (!(opmsk & CONTROL_OP_GET_DEF)) {
			RTS_WARNING("%s(%d), %s(%d) not support GET_DEF",
				entity_name(tsf->entity), tsf->entity,
				cs_name(tsf->entity, tsf->cs), tsf->cs);
			stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
			return;
		}
		if (pctl->get_def)
			len = pctl->get_def(pctl, tsf);

		value = pctl->attr.def;
		break;
	default:
		RTS_WARNING("invalid request %d in %s(%d), %s(%d)",
			tsf->setup.bRequest,
			entity_name(tsf->entity), tsf->entity,
			cs_name(tsf->entity, tsf->cs), tsf->cs);
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
		return;
	}

	if (getlen < len) {
		RTS_ERR("%s(%d), %s(%d) has more data than request length\n",
			entity_name(tsf->entity), tsf->entity,
			cs_name(tsf->entity, tsf->cs), tsf->cs);
		stall_with_error(tsf, VC_ERR_WRONG_STATE, 0);
		return;
	}

	if (len > 8 && value) {
		addr = value & 0xffffffff;
		send_lock_response(tsf, pctl, (void *)addr, len);
	} else
		send_number_response(tsf, value, len);

	if (pctl->auto_recovery)
		pctl->attr.last = VC_ERR_NO_ERROR;
}

