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

static struct vs_probe_commit_control g_vsprobe = {
	.bmHint = 0,
	.bFormatIndex = 1,
	.bFrameIndex = 1,
	.dwFrameInterval = FrameUnits / 30,
	.dwMaxVideoFrameSize = 640 * 480 * 2,
	.wDelay = 0x0020,
#ifdef CONFIG_UVC_15
	.dwClockFrequency = DEV_CLOCK_FRQ,
	.bmFramingInfo = FRAMING_INFO_FID | FRAMING_INFO_EOF
			| FRAMING_INFO_EOS,
	.bBitDepthLuma = 0x08,
#endif
};

static struct vs_still_probe_commit_control g_vsstillprobe = {
	.bFormatIndex = 1,
	.bFrameIndex = 1,
	.dwMaxVideoFrameSize = 640 * 480 * 2,
};

/* 4.3.1.1 Table 4-75 Video Probe and Commit Controls */
static struct vs_ctl vs_ctl_probe = {
	.info = UVC_CONTROL_CAP_GET | UVC_CONTROL_CAP_SET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_OP_GET_CUR
		| CONTROL_OP_GET_MAX | CONTROL_OP_GET_MIN
		| CONTROL_OP_GET_RES | CONTROL_OP_GET_DEF,
	.len = sizeof(struct vs_probe_commit_control),
};

static struct vs_ctl vs_ctl_commit = {
	.info = UVC_CONTROL_CAP_GET | UVC_CONTROL_CAP_SET,
	.opmask = CONTROL_OP_SET_CUR | CONTROL_OP_GET_CUR,
	.len = sizeof(struct vs_probe_commit_control),
};

/* 4.3.1.7 Table 4-85 Stream Error Code Control */
static struct vs_ctl vs_ctl_errorcode = {
	.info = UVC_CONTROL_CAP_GET,
	.opmask = CONTROL_OP_GET_CUR,
	.len = CONTROL_LEN_1,
};

static uint8_t fpsarray[] = {
	120, 60, 30, 25, 24, 23, 20, 15, 12, 11, 10, 9, 8, 7, 5, 3
};

static uint16_t transfer_size[] = {
	0xC00, 0x7F8, 0x600, 0x400, 0x200, 0x80
};

/*
 * Return the bit position (0..63) of the most significant 1 bit in a word
 * Returns -1 if no 1 bit exists
 */
static inline unsigned long __fls(unsigned long word)
{
	int32_t num;

	num = 32 - 1;

	if (!(word & (~0ul << (32 - 16)))) {
		num -= 16;
		word <<= 16;
	}
	if (!(word & (~0ul << (32 - 8)))) {
		num -= 8;
		word <<= 8;
	}
	if (!(word & (~0ul << (32 - 4)))) {
		num -= 4;
		word <<= 4;
	}
	if (!(word & (~0ul << (32 - 2)))) {
		num -= 2;
		word <<= 2;
	}
	if (!(word & (~0ul << (32 - 1))))
		num -= 1;
	return num;
}

/*
 * __ffs - find first bit in word.
 * @word: The word to search
 *
 * Returns 0..SZLONG-1
 * Undefined if no bit exists, so code should check against 0 first.
 */
static inline unsigned long __ffs(unsigned long word)
{
	return __fls(word & -word);
}

int get_fps_bitmap(struct rts_isp_ability *ability)
{
	int i, j, fps_bitmap = 0;

	if (ability->frmival_type == RTS_V4L2_FRMSIZE_TYPE_DISCRETE) {
		for (i = 0; i < ability->frmival_num; i++)
			for (j = 0; j < RTS_ARRAY_SIZE(fpsarray); j++)
				if ((ability->pfrmivals + i)->denominator
						== fpsarray[j])
					fps_bitmap |= 1 << j;
	} else if (ability->frmival_type ==
				RTS_V4L2_FRMSIZE_TYPE_STEPWISE) {
		for (i = 0; i < RTS_ARRAY_SIZE(fpsarray); i++) {
			if ((ability->frmival.max.numerator * fpsarray[i] <=
				ability->frmival.max.denominator) &&
				(ability->frmival.min.denominator <=
				 ability->frmival.min.numerator
				 * fpsarray[i]))
				fps_bitmap |= 1 << i;
		}
	}

	return fps_bitmap;
}

static uint32_t query_fps(uint8_t fmtidx, uint8_t frmidx)
{
	struct format_setting tmpfs = {
		.width = fmtidx,
		.height = frmidx
	};

	if (xioctl(g_uvcd->uvc_ctrl_fd,
		ANDROIDUVC_IOC_QUERYFORMAT, &tmpfs)) {
		RTS_ERR("fail to query fps");
		return -1;
	}

	return tmpfs.fps;
}

static void video_streaming_probe_request(
	struct vs_probe_commit_control *pvsctl,
	uint8_t const req, int isnegotiating)
{
	uint32_t fps;
	uint32_t fps_bitmap;

	if (isnegotiating) {
		fps_bitmap = query_fps(pvsctl->bFormatIndex,
					pvsctl->bFrameIndex);
		fps = fps_bitmap & (~(UINT32_MAX << RTS_ARRAY_SIZE(fpsarray)));
		if (!fps) {
			RTS_ERR("invalid fps bitmap %d\n", fps_bitmap);
			return;
		}

		switch (req) {
		case UVC_GET_MIN:
			pvsctl->dwFrameInterval =
				FrameUnits / fpsarray[__fls(fps)];
			break;
		case UVC_GET_MAX:
		case UVC_GET_DEF:
			pvsctl->dwFrameInterval =
				FrameUnits / fpsarray[__ffs(fps)];
			break;
		}
	}

	send_response(pvsctl, sizeof(*pvsctl));
}

static int __get_stream_idx(int interface)
{
	int i, stream_idx = -1;

	for (i = 0; i < 2; ++i) {
		if (g_uvcd->stream[i].intf == interface) {
			stream_idx = i;
			break;
		}
	}

	return stream_idx;
}

static void video_streaming_negotiation_request(struct control_transfer *tsf)
{
	int isnegotiatefps = 0, idx;
	struct vs_probe_commit_control vsprobecommittmp;
	struct format_setting tmpfs = {0};
	uint32_t size;

	idx = __get_stream_idx(tsf->interface);
	if (idx < 0) {
		RTS_ERR("invalid interface num");
		return;
	}

	if (tsf->setup.bRequest == UVC_SET_CUR) {
		memcpy(&vsprobecommittmp, tsf->urd.data,
			sizeof(vsprobecommittmp));
		if (tsf->cs == UVC_VS_PROBE_CONTROL)
			isnegotiatefps = !vsprobecommittmp.dwFrameInterval;

		tmpfs.stream_idx = idx;
		tmpfs.width = vsprobecommittmp.bFormatIndex;
		tmpfs.height = vsprobecommittmp.bFrameIndex;

		if (xioctl(g_uvcd->uvc_ctrl_fd,
			ANDROIDUVC_IOC_QUERYFORMAT, &tmpfs) != 0) {
			RTS_ERR("fail to query format");
			return;
		}

		size = tmpfs.width * tmpfs.height;
		vsprobecommittmp.dwMaxVideoFrameSize = size * 2;
		if (tmpfs.type == V4L2_PIX_FMT_H264 ||
			tmpfs.type == V4L2_PIX_FMT_HEVC)
			vsprobecommittmp.dwMaxPayloadTransferSize =
				 transfer_size[3];
		else if (size >= 1920 * 1080 || (size >= 640 * 360 &&
				tmpfs.type == V4L2_PIX_FMT_YUYV))
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[0];
		else if (size >= 1280 * 720)
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[1];
		else if (size > 640 * 480 || tmpfs.type == V4L2_PIX_FMT_YUYV)
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[2];
		else if (size > 320 * 240)
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[3];
		else if (size > 160 * 120)
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[4];
		else
			vsprobecommittmp.dwMaxPayloadTransferSize =
				transfer_size[5];

		if (tsf->cs == UVC_VS_PROBE_CONTROL) {
			memcpy(&g_vsprobe, &vsprobecommittmp,
			       sizeof(struct vs_probe_commit_control));
		} else {
			memcpy(&g_uvcd->stream[idx].commit, &vsprobecommittmp,
			       sizeof(struct vs_probe_commit_control));
			g_uvcd->stream[idx].commit_done = 1;
		}
	} else {
		if (tsf->cs == UVC_VS_PROBE_CONTROL)
			video_streaming_probe_request(&g_vsprobe,
				tsf->setup.bRequest, isnegotiatefps);
		else
			video_streaming_probe_request(
				&g_uvcd->stream[idx].commit,
				tsf->setup.bRequest, 0);
	}
}

static void vs_probe_commit_handler(struct vs_ctl *ctl,
	struct control_transfer *tsf)
{
	switch(tsf->setup.bRequest) {
	case UVC_GET_LEN:
		send_response(&ctl->len, 1);
		break;
	case UVC_GET_INFO:
		send_response(&ctl->info, 1);
		break;
	case UVC_GET_DEF:
	case UVC_GET_MAX:
	case UVC_GET_MIN:
	case UVC_GET_RES:
	case UVC_GET_CUR:
		video_streaming_negotiation_request(tsf);
		break;
	case UVC_SET_CUR:
		if (tsf->setup_phase) {
			recv_request_parameter(tsf);
			return;
		}
		video_streaming_negotiation_request(tsf);
		break;
	default:
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
	}
}

static void vs_errorcode_handler(struct vs_ctl *ctl,
	struct control_transfer *tsf)
{
	__u8 status = VS_ERR_NO_ERROR;

	switch (tsf->setup.bRequest) {
	case UVC_GET_INFO:
		send_response(&ctl->info, 1);
		break;
	case UVC_GET_CUR:
		send_response(&status, 1);
		break;
	default:
		stall_with_error(tsf, VC_ERR_INVALID_REQUEST, 0);
	}
}

/* A.9.8. Table A-16 VideoStreaming Interface Control Selectors */
struct vs_ctrl_handler vsif_handlers[VSIF_MAX_CONTROL + 1] = {
	VS_CTRL_HANDLER(UVC_VS_PROBE_CONTROL,
		"Probe", &vs_ctl_probe, vs_probe_commit_handler),
	VS_CTRL_HANDLER(UVC_VS_COMMIT_CONTROL,
		"Commit", &vs_ctl_commit, vs_probe_commit_handler),
	VS_CTRL_HANDLER(UVC_VS_STILL_PROBE_CONTROL,
		"Still Probe",          NULL, NULL),
	VS_CTRL_HANDLER(UVC_VS_STILL_COMMIT_CONTROL,
		"Still Commit",         NULL, NULL),
	VS_CTRL_HANDLER(UVC_VS_STILL_IMAGE_TRIGGER_CONTROL,
		"Still Image Trigger",  NULL, NULL),
	VS_CTRL_HANDLER(UVC_VS_STREAM_ERROR_CODE_CONTROL,
		"Stream Error Code", &vs_ctl_errorcode, vs_errorcode_handler),
	VS_CTRL_HANDLER(UVC_VS_GENERATE_KEY_FRAME_CONTROL,
		"Generate Key Frame",   NULL, NULL),
	VS_CTRL_HANDLER(UVC_VS_UPDATE_FRAME_SEGMENT_CONTROL,
		"Update Frame Segment", NULL, NULL),
	VS_CTRL_HANDLER(UVC_VS_SYNC_DELAY_CONTROL,
		"Synch Delay",          NULL, NULL),
};

