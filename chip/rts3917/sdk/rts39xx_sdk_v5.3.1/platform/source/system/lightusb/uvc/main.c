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
#include <stdio.h>
#include <json-c/json.h>
#include "uvcd.h"

#define SUPPORT_H264
#define SUPPORT_H265

#define VIDEO_IN_DEV	"/dev/video51"
#define VIDEO_OUT_DEV	"/dev/video41"
#define UVC_CTRL_DEV	"/dev/android_uvc"


static int jpg_quality = 75;
static uint32_t timeout = 1000;
struct uvc_daemon *g_uvcd;

static int eventloop = 1;
static int streamloop[MAX_WAYS];
static int streamflag[MAX_WAYS];
#define STREAMLOOP(idx) (eventloop && streamloop[idx])

enum mode {
	NORMAL,
	LOW_LATENCY_MODE,
};

static int strm_mode = LOW_LATENCY_MODE;

struct entity_handler entity_mapper[UVC_MAX_ENTIRY + 1] = {
	ENT_HANDLER(ENT_ID_CONTROL_INTERFACE, "Control Interface",
			vcif_handlers, VCIF_MAX_CONTROL, 0x3),
	ENT_HANDLER(ENT_ID_CAMERA_TERMINAL,   "Camera Terminal",
			NULL,          CT_MAX_CONTROL, 0xfffff),
	ENT_HANDLER(ENT_ID_PROCESSING_UNIT,   "Processing Unit",
			pu_handlers,   PU_MAX_CONTROL, 0x7ffff),
	ENT_HANDLER(ENT_ID_DEFAULT_EXTENSION_UNIT,    "Extension Unit",
			NULL,          DEFAULT_XU_MAX_CONTROL, 0xffff),
	ENT_HANDLER(ENT_ID_ENCODING_UNIT,     "Encoding Unit",
			NULL,          EU_MAX_CONTROL, 0xfffff),
	ENT_HANDLER(ENT_ID_OUTPUT_TERMINAL,   "Output Terminal",
			NULL,          OT_MAX_CONTROL, 0),
};

static const char *request_name(__u8 request_id)
{
	switch (request_id) {
	case UVC_SET_CUR:
		return "SET_CUR";
	case UVC_GET_CUR:
		return "GET_CUR";
	case UVC_GET_MIN:
		return "GET_MIN";
	case UVC_GET_MAX:
		return "GET_MAX";
	case UVC_GET_RES:
		return "GET_RES";
	case UVC_GET_LEN:
		return "GET_LEN";
	case UVC_GET_INFO:
		return "GET_INFO";
	case UVC_GET_DEF:
		return "GET_DEF";
	default:
		return NULL;
	}
}

static void video_control_request(struct control_transfer *tsf)
{
	struct entity_handler *ent_hdl;
	struct vc_ctrl_handler *cs_hdl;
	uint8_t req = tsf->setup.bRequest;

	if (tsf->entity > UVC_MAX_ENTIRY) {
		RTS_WARNING("invalid entity id %d", tsf->entity);
		stall_with_error(tsf, VC_ERR_INVALID_UNIT, 0);
		return;
	}

	ent_hdl = &entity_mapper[tsf->entity];
	if (!ent_hdl->cs_mapper) {
		RTS_WARNING("no handler for %s(%d)",
			ent_hdl->name, tsf->entity);
		stall_with_error(tsf, VC_ERR_WRONG_STATE, 0);
		return;
	}

	if (tsf->cs > ent_hdl->max) {
		RTS_WARNING("invalid control selector %d in %s",
			tsf->cs, ent_hdl->name);
		stall_with_error(tsf, VC_ERR_INVALID_CTRL, 0);
		return;
	}

	cs_hdl = &ent_hdl->cs_mapper[tsf->cs];
	if (!cs_hdl->item) {
		RTS_WARNING("no handler for %s(%d), %s(%d)",
			ent_hdl->name, tsf->entity,
			cs_hdl->name, tsf->cs);
		stall_with_error(tsf, VC_ERR_INVALID_CTRL, 0);
		return;
	}

	if (!(ent_hdl->mask & (0x1 << cs_hdl->mask_bit))) {
		RTS_ERR("invalid ctrl %s in %s,mask:0x%x, bit:0x%x\n",
			ent_hdl->cs_mapper[tsf->cs].name,
			ent_hdl->name, ent_hdl->mask,
			cs_hdl->mask_bit);
		stall_with_error(tsf, VC_ERR_INVALID_CTRL, 0);
		return;
	}

	if (req >= UVC_GET_CUR && req <= UVC_GET_DEF && cs_hdl->get) {
		RTS_DEBUG("%s %s, %s\n", request_name(req),
			ent_hdl->name, cs_hdl->name);
		cs_hdl->get(cs_hdl->item, tsf);
	} else if (req == UVC_SET_CUR && cs_hdl->set) {
		if (tsf->setup_phase)
			RTS_DEBUG("SET_CUR %s, %s\n",
					ent_hdl->name, cs_hdl->name);
		else
			RTS_DEBUG(
				"SET_CUR Parameters: 0x%x 0x%x 0x%x 0x%x\n",
				tsf->urd.data[0], tsf->urd.data[1],
				tsf->urd.data[2], tsf->urd.data[3]);
		cs_hdl->set(cs_hdl->item, tsf);
	} else {
		RTS_WARNING("invalid request %s(%d) for %s(%d), %s(%d)",
			request_name(req), req,
			ent_hdl->name, tsf->entity,
			cs_hdl->name, tsf->cs);
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST,
			req == UVC_SET_CUR ? 1 : 0);
	}
}

static void video_streaming_request(struct control_transfer *tsf)
{
	struct vs_ctrl_handler *vcs_hdl;
	uint8_t req = tsf->setup.bRequest;

	if (tsf->entity != ENT_ID_STREAMING_INTERFACE) {
		RTS_WARNING("invalid entity id %d", tsf->entity);
		stall_with_error(tsf, VC_ERR_INVALID_UNIT, 0);
		return;
	}

	if (tsf->cs > VSIF_MAX_CONTROL) {
		RTS_WARNING("invalid control selector %d", tsf->cs);
		stall_with_error(tsf, VC_ERR_INVALID_CTRL, 0);
		return;
	}

	vcs_hdl = &vsif_handlers[tsf->cs];
	if (!vcs_hdl->item) {
		RTS_WARNING("no handler for %s(%d)", vcs_hdl->name, tsf->cs);
		stall_with_error(tsf, VC_ERR_INVALID_CTRL, 0);
		return;
	}

	RTS_DEBUG("Streaming Interface, %s %s",
		request_name(req), vcs_hdl->name);
	vcs_hdl->hdl(vcs_hdl->item, tsf);
}

/*
 * Request Layout:
 * ========================================================
 * bmRequestType:
 *   Direction(b7): 0-out, 1-in
 *   Type(b6-5): 0-standard, 1-class, 2-vendor, 3-reserved
 *   Recipient(b4-0): 1-interface, 2-endpoint
 * --------------------------------------------------------
 * bRequest:
 *   Set: SET_CUR
 *   Get: GET_CUR/MIN/MAX/RES/LEN/INFO/DEF
 * --------------------------------------------------------
 * wValue:
 *   High Byte: Control Selector ID
 *   Low Byte: Zero
 * --------------------------------------------------------
 * wIndex:
 *   High Byte: Entity ID, 0 for entirety
 *   Low Byte: Interface/Endpoint Number
 * --------------------------------------------------------
 * wLength:
 */
static int is_valid_request(struct control_transfer *tsf)
{
	/* filter USB_RECIP_ENDPOINT etc. handled by kernel */
	if ((tsf->setup.bRequestType & USB_RECIP_MASK) !=
		USB_RECIP_INTERFACE) {
		RTS_WARNING("bad request, recip isn't interface");
		return 0;
	}

	/* filter USB_TYPE_STANDARD, USB_TYPE_VENDOR etc. */
	if ((tsf->setup.bRequestType & USB_TYPE_MASK) !=
		USB_TYPE_CLASS) {
		RTS_WARNING("bad request, not class request");
		return 0;
	}

	/* filter UVC_SET/GET_XXX_ALL etc. not support. */
	switch (tsf->setup.bRequest) {
	case UVC_SET_CUR:
	case UVC_GET_CUR:
	case UVC_GET_MIN:
	case UVC_GET_MAX:
	case UVC_GET_RES:
	case UVC_GET_LEN:
	case UVC_GET_INFO:
	case UVC_GET_DEF:
		return 1;
	default:
		RTS_WARNING("request %d not supported", tsf->setup.bRequest);
		return 0;
	}
}

static int is_streaming_interface(int interface)
{
	int i;

	if (g_uvcd->stream->intf == interface)
		return 1;

	return 0;
}

/* handle control transfer requests, including setup and data stages */
static void handle_control_transfer(struct control_transfer *tsf)
{
	if (!is_valid_request(tsf))
		goto fail;

	if (tsf->interface == g_uvcd->ctl_intf) {
		video_control_request(tsf);
	} else if (is_streaming_interface(tsf->interface)) {
		video_streaming_request(tsf);
	} else {
		RTS_WARNING("invalid interface %d", tsf->interface);
		goto fail;
	}

	return;
fail:
	protocol_stall(tsf, 0);
}

static int __wait_commit_done(struct uvc_stream *stream)
{
	int count = 0;

	while (STREAMLOOP(stream->idx)) {
		if (stream->commit_done) {
			stream->commit_done = 0;
			return 0;
		}

		if (count++ == 10)
			return 0;

		usleep(1000);
	}

	return -1;
}

static int init_v4l2(struct uvc_stream *stream)
{
	int ret = -1;
	enum v4l2_buf_type type;
	struct v4l2_format fmt = {0};
	struct v4l2_requestbuffers req = {0};

	if (!stream->still_trigger) {
		if (__wait_commit_done(stream))
		return -1;
	}

	stream->commitfs.stream_idx = stream->idx;
	if (stream->still_trigger) {
		stream->commitfs.width = stream->still_commit.bFormatIndex;
		stream->commitfs.height = stream->still_commit.bFrameIndex;
		stream->commitfs.still_image = 1;
	} else {
		stream->commitfs.width  = stream->commit.bFormatIndex;
		stream->commitfs.height = stream->commit.bFrameIndex;
		stream->commitfs.still_image = 0;
	}

	if (xioctl(g_uvcd->uvc_ctrl_fd,
		ANDROIDUVC_IOC_QUERYFORMAT, &stream->commitfs)) {
		RTS_ERR("queryformat err, fmtIndex:%d, frameIndex:%d\n",
			stream->commit.bFormatIndex,
			stream->commit.bFrameIndex);
		goto out;
	}

	stream->commitfs.fps = FrameUnits / stream->commit.dwFrameInterval;

	fmt.type                = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	fmt.fmt.pix.width       = stream->commitfs.width;
	fmt.fmt.pix.height      = stream->commitfs.height;
	fmt.fmt.pix.pixelformat = stream->commitfs.type;
	fmt.fmt.pix.sizeimage = 1;
	fmt.fmt.pix.field       = V4L2_FIELD_INTERLACED;
	RTS_DEBUG("%c%c%c%c %dx%d@%dfps",
		(__u8)stream->commitfs.type,
		(__u8)(stream->commitfs.type >> 8),
		(__u8)(stream->commitfs.type >> 16),
		(__u8)(stream->commitfs.type >> 24),
		stream->commitfs.width, stream->commitfs.height,
		stream->commitfs.fps);

	if (xioctl(stream->out_fd, VIDIOC_S_FMT, &fmt)) {
		RTS_ERR("setformat error, width: %d, height: %d\n",
			stream->commitfs.width, stream->commitfs.height);
		goto out;
	}

	req.count  = BUFFER_COUNT;
	req.type   = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	req.memory = V4L2_MEMORY_USERPTR;
	if (xioctl(stream->out_fd, VIDIOC_REQBUFS, &req) == -1) {
		RTS_ERR("fail to request %d buffers\n", req.count);
		goto out;
	}

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	if (xioctl(stream->out_fd, VIDIOC_STREAMON, &type)) {
		RTS_ERR("streamon error\n");
		goto out;
	}

	ret = 0;
out:
	return ret;
}

static int __create_encode_channel(struct uvc_stream *stream)
{
	int ret;
#ifdef SUPPORT_H264
	struct rts_h264_attr h264_attr = {0};
	struct rts_h264_ctrl *ctrl = NULL;
#endif
#ifdef SUPPORT_H265
	struct rts_h265_attr h265_attr = {0};
#endif
	struct rts_jpgenc_attr jpg_attr = {
		.rotation = RTS_AV_ROTATION_0,
	};

	if (stream->encode_ch >= 0)
		return 0;

	switch (stream->commitfs.type) {
	case V4L2_PIX_FMT_H264:
#ifdef SUPPORT_H264
		h264_attr.level = H264_LEVEL_4;
		h264_attr.rotation = RTS_AV_ROTATION_0;
		stream->encode_ch = rts_av_create_h264_chn(&h264_attr);
		if (stream->encode_ch < 0) {
			RTS_ERR("fail to create h264 channel\n");
			return -1;
		}

		ret = rts_av_set_h264_sei_padding(stream->encode_ch, 1);
		if (ret)
			RTS_ERR("fail to set h264 sei padding\n");

		if (rts_av_query_h264_ctrl(stream->encode_ch, &ctrl)) {
			RTS_ERR("fail to query h264 ctrl\n");
			return -1;
		}

		ctrl->bitrate_mode = RTS_BITRATE_MODE_CBR;
		ctrl->bitrate = 8 * 1024 * 1024;
		ctrl->min_qp = 28;
		ctrl->intra_min_qp = 28;
		ctrl->max_pic_size = 600 * 1000; //600KB
		ctrl->qp = 28;
		if (rts_av_set_h264_ctrl(ctrl)) {
			RTS_ERR("fail to set h264 to VBR\n");
			return -1;
		}

		stream->out_ch = stream->encode_ch;
#else
		RTS_ERR("not support h264, should not be here");
		return -1;
#endif
		break;
	case V4L2_PIX_FMT_HEVC:
#ifdef SUPPORT_H265
		h265_attr.level = H265_LEVEL_5;
		h265_attr.tier = 0;
		h265_attr.rotation = RTS_AV_ROTATION_0;
		stream->encode_ch = rts_av_create_h265_chn(&h265_attr);
		if (stream->encode_ch < 0) {
			RTS_ERR("fail to create h265 channel\n");
			return -1;
		}
		stream->out_ch = stream->encode_ch;
		ret = rts_av_set_h265_sei_padding(stream->encode_ch, 1);
		if (ret)
			RTS_ERR("fail to set h265 sei padding\n");
#else
		RTS_ERR("not support h265, should not be here");
		return -1;
#endif
		break;
	case V4L2_PIX_FMT_MJPEG:
		stream->encode_ch = rts_av_create_mjpeg_chn(&jpg_attr);
		if (stream->encode_ch < 0) {
			RTS_ERR("fail to create mjpeg channel\n");
			return -1;
		}

		ret = rts_av_set_mjpeg_quality(stream->encode_ch,
					jpg_quality);
		if (RTS_IS_ERR(ret)) {
			RTS_ERR("fail to set mjpeg quality\n");
			return -1;
		}

		stream->out_ch = stream->encode_ch;
		break;
	default:
		stream->out_ch = stream->isp_ch;
		stream->encode_ch = -1;
		break;
	}
	stream->enc_type = stream->commitfs.type;
	return 0;
}


static void clean_rtstream(struct uvc_stream *stream)
{
	if (stream->out_ch >= 0) {
		rts_av_stop_recv(stream->out_ch);
		stream->out_ch = -1;
	}

	if (stream->encode_ch >= 0) {
		rts_av_disable_chn(stream->encode_ch);
		rts_av_destroy_chn(stream->encode_ch);
		stream->encode_ch = -1;
	}

	if (stream->isp_ch >= 0) {
		rts_av_disable_chn(stream->isp_ch);
		rts_av_destroy_chn(stream->isp_ch);
		stream->isp_ch = -1;
	}
}

static int init_rtstream(struct uvc_stream *stream)
{
	int ret = -1;
	struct rts_vin_attr attr = {
		.vin_mode = 0,
		.vin_id = stream->idx,
		.vin_buf_num = 2,
	};
	struct rts_av_profile profile;
	int ae_timeout = 20;

	if (stream->commitfs.type == V4L2_PIX_FMT_H264 ||
			stream->commitfs.type == V4L2_PIX_FMT_HEVC)
		if (!stream->idx) {
			attr.vin_buf_num = 1;
			attr.vin_mode = RTS_AV_VIN_RING_MODE;
		}

	if (stream->commitfs.type == V4L2_PIX_FMT_MJPEG) {
		if (strm_mode && !stream->idx) {
			attr.vin_buf_num = 1;
			attr.vin_mode = RTS_AV_VIN_DIRECT_MODE;
		}
	}

	stream->isp_ch = rts_av_create_vin_chn(&attr);
	if (stream->isp_ch < 0) {
		RTS_ERR("fail to create vin channel\n");
		goto out;
	}

	if (set_ctrl_curr(RTS_ISP_CTRL_ID_3DNR, 1))
		goto out;

	profile.fmt = RTS_V_FMT_YUV420SEMIPLANAR;
	if (stream->commitfs.type == V4L2_PIX_FMT_YUYV)
		profile.fmt = RTS_V_FMT_YUYV;
	profile.video.width = stream->commitfs.width;
	profile.video.height = stream->commitfs.height;
	profile.video.denominator = stream->commitfs.fps;
	profile.video.numerator = 1;
	if (rts_av_set_profile(stream->isp_ch, &profile)) {
		RTS_ERR("fail to set isp profile\n");
		goto out;
	}

	if (__create_encode_channel(stream))
		goto out;

	if (stream->encode_ch >= 0)
		rts_av_bind(stream->isp_ch,
				stream->encode_ch);
	ret = rts_av_enable_chn(stream->isp_ch);
	if (ret)
		goto out;

	pthread_mutex_lock(&g_uvcd->ae_mutex);
	if (!g_uvcd->ae_stat) {
		/* wait not more than 450 ms after isp channel
		 * enable for ae ready.
		 * ae_stat is shared between all streams
		*/
		usleep(50 * 1000);
		while (eventloop) {
			if (!rts_av_query_isp_ae(&g_uvcd->ae_stat))
				break;

			if (ae_timeout-- >= 1) {
				usleep(20 * 1000);
				continue;
			}
			RTS_ERR("fail to query isp ae ctrl\n");
			pthread_mutex_unlock(&g_uvcd->ae_mutex);
			goto out;
		}
	}
	pthread_mutex_unlock(&g_uvcd->ae_mutex);

	if (stream->encode_ch >= 0)
		rts_av_enable_chn(stream->encode_ch);

	rts_av_start_recv(stream->out_ch);

	ret = 0;
out:
	return ret;
}

static void clean_v4l2(struct uvc_stream *stream)
{
	enum v4l2_buf_type type;
	struct v4l2_requestbuffers req;

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	if (xioctl(stream->out_fd, VIDIOC_STREAMOFF, &type) < 0)
		RTS_ERR("%s streamoff fail\n", __func__);

	req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	req.count = 0;
	req.memory = V4L2_MEMORY_USERPTR;
	if (xioctl(stream->out_fd, VIDIOC_REQBUFS, &req) < 0)
		RTS_ERR("%s release buf fail\n", __func__);
}

static int send_v4l2_buffer(struct uvc_stream *stream,
		struct v4l2_buffer *buffer)
{
	int count = 0;

	while (STREAMLOOP(stream->idx) &&
		xioctl(stream->out_fd, VIDIOC_QBUF, buffer)) {
		if (errno != EAGAIN || !STREAMLOOP(stream->idx)) {
			RTS_WARNING("QBUF error");
			return -1;
		}
		count++;
		if (count > 1000) {
			RTS_ERR("QBUF error\n", count);
			return -1;
		}
		usleep(1000);
	}
	return 0;
}

static int wait_v4l2_dqbuf(struct uvc_stream *stream,
		struct rts_av_buffer *rts_buf)
{
	struct v4l2_buffer v4l2_buf = {0};
	int count = 0;

	v4l2_buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	v4l2_buf.memory = V4L2_MEMORY_USERPTR;

	while (STREAMLOOP(stream->idx) &&
		xioctl(stream->out_fd, VIDIOC_DQBUF, &v4l2_buf)) {
		if (errno != EAGAIN || !STREAMLOOP(stream->idx)) {
			RTS_WARNING("DQBUF error");
			return -1;
		}
		count++;
		if (count > 1000) {
			RTS_ERR("DQBUF error\n");
			if (xioctl(g_uvcd->uvc_ctrl_fd,
				ANDROIDUVC_IOC_RESET_EP, &stream->idx) < 0)
				RTS_ERR("RESET ep fail\n");
		}
		usleep(1000);
	}
	return 0;
}

static void send_rts_buffer(struct uvc_stream *stream,
		struct rts_av_buffer *buffer)
{
	struct v4l2_buffer v4l2_buf = {0};

	v4l2_buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	v4l2_buf.memory = V4L2_MEMORY_USERPTR;
	v4l2_buf.index = 0;
	v4l2_buf.m.userptr = (unsigned long)buffer->vm_addr;
	v4l2_buf.length = buffer->length;
	v4l2_buf.bytesused = buffer->bytesused;
	v4l2_buf.reserved = buffer->timestamp / 1000;

	if (send_v4l2_buffer(stream, &v4l2_buf) < 0)
		return;

	wait_v4l2_dqbuf(stream, buffer);
}

static void *video_thread(void *arg)
{
	struct uvc_stream *stream = (struct uvc_stream *)arg;
	char thread_name[16] = {0};

	snprintf(thread_name, 16, "video-stream%d", stream->idx);
	prctl(PR_SET_NAME, thread_name);

	while (eventloop) {
		streamloop[stream->idx] = 1;
		if (!streamflag[stream->idx]) {
			usleep(1000);
			continue;
		}

		if (!STREAMLOOP(stream->idx))
			continue;

		if (init_v4l2(stream)) {
			clean_v4l2(stream);
			continue;
		}

		if (init_rtstream(stream)) {
			clean_rtstream(stream);
			clean_v4l2(stream);
			continue;
		}

		while (STREAMLOOP(stream->idx)) {
			struct rts_av_buffer *rts_buf = NULL;

			if (rts_av_recv_block(stream->out_ch, &rts_buf, 1000))
				continue;

			send_rts_buffer(stream, rts_buf);
			rts_av_put_buffer(rts_buf);

			if (stream->still_trigger == 1)
				break;
		}
		usleep(50 * 1000);
		clean_v4l2(stream);
		clean_rtstream(stream);

	}

	eventloop = 0;
	return NULL;
}

static void *event_thread(void *arg)
{
	int i, ret;
	struct control_transfer tsf = {0};
	struct uvc_daemon *daemon = (struct uvc_daemon *)arg;
	char thread_name[16] = {0};

	snprintf(thread_name, 16, "video-event");
	prctl(PR_SET_NAME, thread_name);
	while (eventloop) {
		struct pollfd fds;
		struct v4l2_event event;

		fds.fd = daemon->stream->out_fd;
		fds.events = POLLPRI;

		ret = poll((struct pollfd *)&fds, 1, 1);
		if (ret < 0) {
			RTS_ERR("poll error");
			return NULL;
		} else if (ret == 0) {
			continue;
		}

		//struct uvc_stream *stream;

		if (!(fds.revents & POLLPRI))
			continue;

		//stream = &daemon->stream;
		ret = xioctl(daemon->stream->out_fd, VIDIOC_DQEVENT, &event);
		if (ret < 0) {
			RTS_ERR("dqevent error");
			return NULL;
		}

			switch (event.type) {
			case UVC_EVENT_STREAMON:
				RTS_DEBUG("STREAM %d ON", i);
				streamflag[i] = 1;
				break;
			case UVC_EVENT_STREAMOFF:
				RTS_DEBUG("STREAM %d OFF", i);
				streamloop[i] = 0;
				streamflag[i] = 0;
				break;
			case UVC_EVENT_DISCONNECT:
				RTS_DEBUG("STREAM %d DISCONNECT", i);
				streamloop[i] = 0;
				break;
			case UVC_EVENT_SETUP:
				memcpy(&tsf.setup, event.u.data,
					sizeof(struct usb_ctrlrequest));
				tsf.cs = (__u8)(tsf.setup.wValue >> 8);
				tsf.entity = (__u8)(tsf.setup.wIndex >> 8);
				tsf.interface = (__u8)tsf.setup.wIndex & 0x7f;
				tsf.setup_phase = 1;
				handle_control_transfer(&tsf);
				break;
			case UVC_EVENT_DATA:
				tsf.setup_phase = 0;
				memcpy(&tsf.urd, event.u.data,
					sizeof(event.u.data));
				handle_control_transfer(&tsf);
				break;
			}
	}

	return NULL;
}

static int __get_strm_info(int idx, uint32_t *max_w, uint32_t *max_h)
{
	struct rts_isp_ability *ability = NULL;
	struct rts_isp_image_size size;
	int isp_ch = -1;
	struct rts_vin_attr attr = {
		.vin_id = idx,
		.vin_buf_num = 1,
	};
	int ret = 0;

	if (idx > MAX_WAYS || !max_w || !max_h)
		return -1;

	isp_ch = rts_av_create_vin_chn(&attr);
	if (isp_ch < 0) {
		RTS_ERR("fail to create vin channel\n");
		return -1;
	}

	if (!idx) {
		rts_av_get_isp_crop(isp_ch, &g_uvcd->ori);
		ret = rts_av_set_isp_fov_mode(isp_ch, 1);
		if (ret) {
			RTS_ERR("enable fov fail, ret = %d\n", ret);
			goto out;
		}
		ret = rts_isp_get_image_size(ISP0, &size);
		if (ret) {
			RTS_ERR("fail to get image size\n");
			goto out;
		}

		*max_w = size.isp_final_size.w;
		*max_h = size.isp_final_size.h;
	} else {
		ret = rts_av_query_isp_ability(isp_ch, &ability);
		if (ret) {
			RTS_ERR("fail to query isp ability");
			goto out;
		}

		*max_w = ability->resolution.max_width;
		*max_h = ability->resolution.max_height;
		RTS_SAFE_RELEASE(ability, rts_av_release_isp_ability);
	}
out:
	rts_av_destroy_chn(isp_ch);
	isp_ch = -1;
	return ret;
}

static int subscribe_uvc_events(struct uvc_daemon *daemon)
{
	int i, ret = -1;
	struct v4l2_event_subscription ves = {0};
	struct uvc_stream *stream;

	stream = &daemon->stream[0];
	ves.type = UVC_EVENT_SETUP;
	if (xioctl(stream->out_fd, VIDIOC_SUBSCRIBE_EVENT, &ves)) {
		RTS_ERR("fail to subscribe SETUP event");
		goto out;
	}

	ves.type = UVC_EVENT_DATA;
	if (xioctl(stream->out_fd, VIDIOC_SUBSCRIBE_EVENT, &ves)) {
		RTS_ERR("fail to subscribe DATA event");
		goto out;
	}

	ves.type = UVC_EVENT_STREAMON;
	if (xioctl(daemon->stream->out_fd, VIDIOC_SUBSCRIBE_EVENT, &ves)) {
		RTS_ERR("fail to subscribe STREAMON event");
		goto out;
	}

	ves.type = UVC_EVENT_STREAMOFF;
	if (xioctl(daemon->stream->out_fd, VIDIOC_SUBSCRIBE_EVENT, &ves)) {
		RTS_ERR("fail to subscribe STREAMOFF event");
		goto out;
	}

	ves.type = UVC_EVENT_DISCONNECT;
	if (xioctl(daemon->stream->out_fd, VIDIOC_SUBSCRIBE_EVENT, &ves)) {
		RTS_ERR("fail to subscribe DISCONNECT event");
		goto out;
	}

	ret = 0;
out:
	return ret;
}

static int __open_wait(char *path, int flags)
{
	int fd = -1;

	while (eventloop) {
		fd = open(path, flags | O_NONBLOCK);
		if (fd < 0)
			usleep(10 * 1000);
		else
			break;
	}

	return fd;
}

static int init_uvcd(struct uvc_daemon *daemon)
{
	int i = 0;
	struct uvc_stream *stream;
	int use_cfgfs = 1;

	daemon->stream = (struct uvc_stream *)calloc(1, sizeof(struct uvc_stream));
	if (!daemon->stream) {
		RTS_ERR("fail to calloc uvc_stream");
		return -1;
	}

	daemon->log_buf = calloc(1, CONTROL_LEN_MAX);
	if (!daemon->log_buf) {
		RTS_ERR("fail to calloc buffer for log\n");
		return -1;
	}

	pthread_mutex_init(&daemon->ae_mutex, NULL);
	daemon->uvc_ctrl_fd = __open_wait(UVC_CTRL_DEV, O_RDWR);
	if (daemon->uvc_ctrl_fd < 0) {
		RTS_ERR("fail to open %s", UVC_CTRL_DEV);
		return -1;
	}

	stream = daemon->stream;
	stream->idx = 0;
	stream->isp_ch = -1;
	stream->encode_ch = -1;
	stream->out_ch = -1;
	stream->enc_type = -1;

	__get_strm_info(0, &stream->max_width,
					&stream->max_height);

	daemon->ctl_intf = xioctl(daemon->uvc_ctrl_fd,
				ANDROIDUVC_IOC_CTL_INTF, NULL);
	if (daemon->ctl_intf < 0) {
		RTS_ERR("fail to get ctl interface");
		return -1;
	}

	stream->out_fd = __open_wait(VIDEO_OUT_DEV, O_WRONLY);
	if (stream->out_fd  < 0) {
		RTS_ERR("fail to open %s\n", VIDEO_OUT_DEV);
		return -1;
	}
	stream->intf = xioctl(daemon->uvc_ctrl_fd,
				ANDROIDUVC_IOC_STREAM_INTF, &i);
	if (stream->intf < 0)
		return -1;
	if (subscribe_uvc_events(daemon))
		return -1;

	daemon->use_base = 0;

	return 0;
}

static void destroy_uvcd(struct uvc_daemon *daemon)
{
	int i;

	pthread_mutex_destroy(&daemon->ae_mutex);
	RTS_SAFE_RELEASE(daemon->ae_stat, rts_av_release_isp_ae);
	if (daemon->stream)
		RTS_SAFE_CLOSE(daemon->stream->out_fd, close);

	RTS_SAFE_RELEASE(daemon->stream, free);
	RTS_SAFE_CLOSE(daemon->uvc_ctrl_fd, close);
	RTS_SAFE_RELEASE(daemon->log_buf, free);
	RTS_SAFE_RELEASE(daemon->res, free);
	RTS_SAFE_RELEASE(g_uvcd->dw_configcaps, free);
	RTS_SAFE_RELEASE(daemon, free);
	rts_set_log_file(NULL);
}

static void Termination(int sign)
{
	eventloop = 0;
}

int main(int argc, char **argv)
{
	int i;
	int ret;

	signal(SIGINT, Termination);
	signal(SIGTERM, Termination);

	rts_av_init();

	RTS_CALLOC_STRU(g_uvcd);
	if (!g_uvcd) {
		RTS_ERR("no more memory");
		goto out1;
	}

	if (init_uvcd(g_uvcd))
		goto out2;

	pthread_create(&g_uvcd->event_tid, NULL, event_thread, g_uvcd);

	pthread_create(&g_uvcd->stream->tid, NULL, video_thread, g_uvcd->stream);

	if (g_uvcd->stream->tid)
		pthread_join(g_uvcd->stream->tid, NULL);

	if (g_uvcd->event_tid)
		pthread_join(g_uvcd->event_tid, NULL);

out2:
	destroy_uvcd(g_uvcd);
out1:
	rts_av_release();
	return 0;
}

