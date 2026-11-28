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
#ifndef _UVCD_H_
#define _UVCD_H_

#include <stdint.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <math.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <dirent.h>
#include <linux/usb/video.h>
#include <linux/videodev2.h>
#include <linux/input.h>
#include <linux/usb/g_uvc.h>

#include <rtscamkit.h>
#include <rtsavapi.h>
#include <rtsvideo.h>
#include <rtsavisp.h>
#include <rts_isp.h>
#include <rts_isp_tuning.h>

#define UVC_CONF_BASE "uvc"

#define safe_strncpy(dst, src, csize, dsize) \
do { \
	if ((csize) >= (dsize)) {\
		strncpy((dst), (src), (dsize)); \
		if (dsize <= strlen(src)) \
			(dst)[(dsize) - 1] = '\0'; \
	} else { \
		strncpy((dst), (src), (csize)); \
		if (csize <= strlen(src)) \
			(dst)[(csize)] = '\0'; \
	} \
} while (0)
#define safe_fstrncpy(dst, src, size) \
do { \
	strncpy((dst), (src), (size)); \
	if (size <= strlen(src)) \
		(dst)[(size) - 1] = '\0'; \
} while (0)

#define METADATA_LEN_MAX	243
extern uint8_t g_metadata_len;
extern uint8_t g_metadata_actual_len;
extern uint8_t g_metadata[METADATA_LEN_MAX];

/* PART 1: defined in UVC spec, but not in kernel header */

/* 2.4.2.2 Table 2-1 Status Packet Format */
struct status_packet_header {
	__u8 bStatusType;	// 1-VideoControl, 2-VideoStreaming
	__u8 bOriginator;	// Interface, Unit or Terminal ID
};

struct vc_status_packet {
	__u8 bStatusType;	// 1-VideoControl, 2-VideoStreaming
	__u8 bOriginator;	// Video control Interface, Units ID
	__u8 bEvent;		// 0-Control Change
	__u8 bSelector;		// Control Selector that issued
	__u8 bAttribute;	// see below
	__u8 bValue[0];
};

struct vs_status_packet {
	__u8 bStatusType;	// 1-VideoControl, 2-VideoStreaming
	__u8 bOriginator;	// Video Streaming interface
	__u8 bEvent;		// 0-Button Press, others-Steam Error
	__u8 bValue[0];		// 0-Button released, 1-Button pressed
};

struct vs_still_probe_commit_control {
	__u8  bFormatIndex;
	__u8  bFrameIndex;
	__u8  bCompressionIndex;
	__u32 dwMaxVideoFrameSize;
	__u32 dwMaxPayloadTransferSize;
} __attribute__((__packed__));

#define STS_PKT_ATTR_VALUE_CHANGE		(0x00)
#define STS_PKT_ATTR_INFO_CHANGE		(0x01)
#define STS_PKT_ATTR_FAILURE_CHANGE		(0x02)
#define STS_PKT_ATTR_MIN_CHANGE			(0x03)
#define STS_PKT_ATTR_MAX_CHANGE			(0x04)

#define VC_STATUS_CHANGE(orig, cs, attr, pvalue, size) \
do { \
	__u8 buffer[sizeof(struct vc_status_packet) + size]; \
	struct vc_status_packet *pkt = (struct vc_status_packet *)buffer; \
	pkt->bStatusType = 0x01; \
	pkt->bOriginator = orig; \
	pkt->bEvent = 0x00; \
	pkt->bSelector = cs; \
	pkt->bAttribute = attr; \
	memcpy(&pkt->bValue, pvalue, size);\
	video_status_change((struct status_packet_header *)&buffer, \
		sizeof(buffer)); \
} while (0)

#define IF_IDX_VIDEOSTREAMING			(0X01)

#define VS_STATUS_CHANGE(orig, pvalue, size) \
do { \
	__u8 buffer[sizeof(struct vs_status_packet) + size]; \
	struct vs_status_packet *pkt = (struct vs_status_packet *)buffer; \
	pkt->bStatusType = 0x02; \
	pkt->bOriginator = orig; \
	pkt->bEvent = 0x00; \
	memcpy(&pkt->bValue, pvalue, size);\
	video_status_change((struct status_packet_header *)&buffer, \
		sizeof(buffer)); \
} while (0)

/* 4.2.1.2 Table 4-7 Request Error Code Control */
#define VC_ERR_NO_ERROR				(0x00)
#define VC_ERR_NOT_READY			(0x01)
#define VC_ERR_WRONG_STATE			(0x02)
#define VC_ERR_POWER				(0x03)
#define VC_ERR_OUT_OF_RANGE			(0x05)
#define VC_ERR_INVALID_UNIT			(0x05)
#define VC_ERR_INVALID_CTRL			(0x06)
#define VC_ERR_INVALID_REQUEST			(0x07)
#define VC_ERR_INVALID_VALUE_WITHIN_RANGE	(0x08)
#define VC_ERR_UNKNOWN				(0xFF)

/*
 * 4.3.1.1 Table 4-75 Video Probe and Commit Controls
 * -------------Video Streaming Interface--------------------
 * uvc_streaming_control defined in kernel belongs to UVC1.1,
 * so define a new structure to support UVC1.0, and UVC1.5
 */
struct vs_probe_commit_control {
	__u16 bmHint;
	__u8  bFormatIndex;
	__u8  bFrameIndex;
	__u32 dwFrameInterval;
	__u16 wKeyFrameRate;
	__u16 wPFrameRate;
	__u16 wCompQuality;
	__u16 wCompWindowSize;
	__u16 wDelay;
	__u32 dwMaxVideoFrameSize;
	__u32 dwMaxPayloadTransferSize;	/* UVC 1.0 end */
	__u32 dwClockFrequency;
	__u8  bmFramingInfo;		/* bitmap define below */
	__u8  bPreferedVersion;
	__u8  bMinVersion;
	__u8  bMaxVersion;		/* UVC 1.1 end */
#ifdef CONFIG_UVC_15
	__u8  bUsage;
	__u8  bBitDepthLuma;
	__u8  bmSettings;
	__u8  bMaxNumberOfRefFramesPlus1;
	__u16 bmRateControlModes;
	__u16 bmLayoutPerStream[4];
#endif
} __attribute__((__packed__));

#define FRAMING_INFO_FID	(1 << 0)
#define FRAMING_INFO_EOF	(1 << 1)
#define FRAMING_INFO_EOS	(1 << 2)

/* 4.3.1.7 Table 4-85 Stream Error Code Control */
#define VS_ERR_NO_ERROR				(0x00)
#define VS_ERR_PROTECTED_CONTENT		(0x01)
#define VS_ERR_INPUT_BUFFER_UNDERRUN		(0x02)
#define VS_ERR_DATA_DISCONTINUITY		(0x03)
#define VS_ERR_OUTPUT_BUFFER_UNDERRUN		(0x04)
#define VS_ERR_OUTPUT_BUFFER_OVERRUN		(0x05)
#define VS_ERR_FORMAT_CHANGE			(0x06)
#define VS_ERR_STILL_IMAGE_CAPTURE		(0x07)

/* A.5. Table A-5 Video Class-Specific VC Interface Descriptor Subtypes */
/* 00~06 is defined in linux/usb/video.h */
#define UVC_VC_ENCODING_UNIT			(0x07)

/* PART 2: structures for uvc daemon */
#define BUFFER_COUNT			(1)
#define DEV_CLOCK_FRQ			(12 * 1000 * 1000)
#define TRANSFER_SIZE			(1024)

/* remap rtstream result to standard value defined in spec */
#define CTL_AE_MODE_MANUAL		(0x01)
#define CTL_AE_MODE_AUTO		(0x08)	/* Aperture Priority Mode */

#define CONTROL_ATTR_SIGNED		(1 << 7)
#define CONTROL_ATTR_UNSIGNED		(0 << 7)

#define CONTROL_OP_GET_CUR		(1 << 0)
#define CONTROL_OP_SET_CUR		(1 << 1)
#define CONTROL_OP_GET_MIN		(1 << 2)
#define CONTROL_OP_GET_MAX		(1 << 3)
#define CONTROL_OP_GET_RES		(1 << 4)
#define CONTROL_OP_GET_DEF		(1 << 5)
#define CONTROL_ALL_GET_OPS \
	(CONTROL_OP_GET_CUR | CONTROL_OP_GET_MIN | CONTROL_OP_GET_MAX |\
	 CONTROL_OP_GET_RES | CONTROL_OP_GET_DEF)

/* Default XU */
#define XU_DUMP_LOG_SIZE		(0x03)
#define XU_DUMP_LOG			(0x04)
#define XU_SET_METADATA_SIZE		(0x05)
#define XU_SET_METADATA			(0x06)
#define XU_CMD_STATUS			(0x0A)
#define XU_DATA_IN_OUT			(0x0B)

/* Custom XU */
#define CUSTXU_CONTROL_ADVANCED_ISP	(0x01)

/* MS XU */
#define MSXU_CONTROL_METADATA			(0x09)
#define MSXU_CONTROL_DIGITALWINDOW		(0x0B)
#define MSXU_CONTROL_DIGITALWINDOW_CONFIG	(0x0C)

#define CONTROL_LEN_1			(1)
#define CONTROL_LEN_2			(2)
#define CONTROL_LEN_4			(4)
#define CONTROL_LEN_8			(8)
/* for set ctrl, data size should less than v4l2_event.u.data - 6 */
#define CONTROL_LEN_SET_MAX_LEN		(58)
#define CONTROL_LEN_MAX			(4096)

/* User defined ENTITY ID, same to f_uvc.h  */
enum {
	ENT_ID_CONTROL_INTERFACE,
	ENT_ID_STREAMING_INTERFACE = 0,
	ENT_ID_CAMERA_TERMINAL,
	ENT_ID_PROCESSING_UNIT,
	ENT_ID_ENCODING_UNIT,
	ENT_ID_DEFAULT_EXTENSION_UNIT,
	ENT_ID_CUSTOM_EXTENSION_UNIT,
	ENT_ID_MS_EXTENSION_UNIT,
	ENT_ID_LAST_EXTENSION_UNIT = ENT_ID_MS_EXTENSION_UNIT,
	ENT_ID_OUTPUT_TERMINAL
};

struct metadata_buffer {
	int		index;
	__u32		length;
	void		*userptr;
	__u32		length_actual;
};

/* User defined ctrls for android_uvc, copy form f_uvc.h */
#define ANDROIDUVC_IOC_MAGIC		(0x74)
#define ANDROIDUVC_SETFORMAT		(1)
#define ANDROIDUVC_CLEARFORMAT		(2)
#define ANDROIDUVC_QUERYFORMAT		(3)
#define ANDROIDUVC_WAIT_STREAM		(4)
#define ANDROIDUVC_STREAM_INTF		(5)
#define ANDROIDUVC_PRODUCE_DESC		(6)
#define ANDROIDUVC_CTL_INTF		(7)
#define ANDROIDUVC_RESET_EP		(8)
#define ANDROIDUVC_GET_METADATA_SUPPORT	(9)
#define ANDROIDUVC_STILL_IMAGE		(0x0A)
#define ANDROIDUVC_STILL_IMAGE_CLEAR		(0x0B)
#define ANDROIDUVC_SEND_METADATAR	(0x0C)

#define ANDROIDUVC_IOC_SETFORMAT	_IOW(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_SETFORMAT, struct format_setting)
#define ANDROIDUVC_IOC_QUERYFORMAT	_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_QUERYFORMAT, struct format_setting)
#define ANDROIDUVC_IOC_CLRFORMAT	_IO(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_CLEARFORMAT)
#define ANDROIDUVC_IOC_WAIT_STREAM	_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_WAIT_STREAM, int)
#define ANDROIDUVC_IOC_STREAM_INTF	_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_STREAM_INTF, int)
#define ANDROIDUVC_IOC_PRODUCE_DESC	_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_PRODUCE_DESC, int)
#define ANDROIDUVC_IOC_CTL_INTF		_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_CTL_INTF, int)
#define ANDROIDUVC_IOC_RESET_EP		_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_RESET_EP, int)
#define ANDROIDUVC_IOC_GET_METADATA_SUPPORT	_IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_GET_METADATA_SUPPORT, int)
#define	ANDROIDUVC_IOC_STILL_IMAGE  _IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_STILL_IMAGE, int)
#define	ANDROIDUVC_IOC_STILL_IMAGE_CLEAR  _IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_STILL_IMAGE_CLEAR, int)
#define ANDROIDUVC_IOC_SEND_METADATA  _IOWR(ANDROIDUVC_IOC_MAGIC, \
	ANDROIDUVC_SEND_METADATAR, struct metadata_buffer)

/* parse uvc_request_data.data */
union request_param {
	__u8 data[60];
	__u8 u8;
	__s8 s8;
	__u16 u16;
	__s16 s16;
	__u32 u32;
	__s32 s32;
	__u64 u64;
};

struct format_setting {
	unsigned int type;
	unsigned short width;
	unsigned short height;
	unsigned int fps;
	unsigned int stream_idx;
	unsigned int still_image;
};

struct control_transfer {
	struct usb_ctrlrequest setup;
	struct uvc_request_data urd;

	__u8 enable;
	__u8 cs;
	__u8 entity;
	__u8 interface;

	__u8 setup_phase;
};

struct ctl_t {
	__u8 info;
	__u8 opmask;
	__u16 len;
	__u8 auto_recovery;
	struct {
		__u32 min;
		__u32 max;
		__u32 res;
		__u32 def;
		__u32 des;
		__u64 last;
	} attr;
	__u16 (*get_cur)(struct ctl_t *, struct control_transfer *);
	__u16 (*get_min)(struct ctl_t *, struct control_transfer *);
	__u16 (*get_max)(struct ctl_t *, struct control_transfer *);
	__u16 (*get_res)(struct ctl_t *, struct control_transfer *);
	__u16 (*get_def)(struct ctl_t *, struct control_transfer *);
	__u16 (*get_len)(struct ctl_t *);
	void (*lock)(void);
	void (*unlock)(void);
};

struct vc_ctrl_handler {
	const char *name;
	struct ctl_t *item;
	int mask_bit;
	void (*get)(struct ctl_t *, struct control_transfer *);
	void (*set)(struct ctl_t *, struct control_transfer *);
};

#define VC_CTRL_HANDLER(_id, _name, _item, _set, _mbit) \
[_id] = { \
	.name = _name, \
	.item = _item, \
	.get = handle_get_request, \
	.set = _set, \
	.mask_bit = _mbit \
}

struct entity_handler {
	const char *name;
	struct vc_ctrl_handler *cs_mapper;
	int max;
	uint32_t mask;
};

#define UVC_MAX_ENTIRY		(7)
extern struct entity_handler entity_mapper[UVC_MAX_ENTIRY + 1];

#define ENT_HANDLER(_id, _name, _mapper, _max, _mask) \
[_id] = { \
	.name = _name, \
	.cs_mapper = _mapper, \
	.max = _max, \
	.mask = _mask \
}

struct vs_ctl {
	unsigned char info;
	unsigned char opmask;
	unsigned char len;
};

struct vs_ctrl_handler {
	const char *name;
	struct vs_ctl *item;
	void (*hdl)(struct vs_ctl *, struct control_transfer *);
};

#define VS_CTRL_HANDLER(_id, _name, _item, _hdl) \
[_id] = { \
	.name = _name, \
	.item = _item, \
	.hdl = _hdl \
}
#endif

#define MAX_DW_CTRL_NUM		32

struct dw_configcaps_t {
	int32_t resolution_x;
	int32_t resolution_y;
	int32_t porch_left;
	int32_t porch_top;
	int32_t porch_right;
	int32_t porch_bottom;
	int32_t nonupscaling_windowsize;
	int32_t min_windowsize;
	int32_t max_windowsize;
};

struct dw_control_t {
	uint32_t dw_mode;
	int32_t origin_x;
	int32_t origin_y;
	int32_t window_size;
};

struct uvc_stream {
	int idx;
	int intf;
	pthread_t tid;

	int out_fd;
	int isp_ch;
	int encode_ch;
	int out_ch;
#ifdef SUPPORT_OSD
	int osdi_status;
	struct osdi_info osdi;
#endif
	struct format_setting commitfs;
	struct vs_probe_commit_control commit;
	struct vs_still_probe_commit_control still_commit;
	int commit_done;
	int still_trigger;
	int enc_type;
	uint32_t max_width;
	uint32_t max_height;

	/* Current digital window control information */
	struct dw_control_t dw_control;

	struct metadata_buffer mbuf;
};

#define MAX_WAYS	(2)

struct uvc_daemon {
	int uvc_ctrl_fd;

	pthread_mutex_t	ae_mutex;
	struct rts_isp_ae_ctrl *ae_stat;

	pthread_t event_tid;
	pthread_t button_event_tid;
	struct uvc_stream *stream;

	struct dw_configcaps_t *dw_configcaps;
	int dw_cfg_num;
	int dw_mode_res[MAX_DW_CTRL_NUM];
	char *res;

	int ctl_intf;
	char *log_buf;

	struct rts_video_rect base_16_9;
	struct rts_video_rect base_4_3;
	struct rts_video_rect ori;
	int use_base;

	struct rts_zoom_attr *zoom_attr;
	void *zoom_hd;
};
extern int nways;
extern struct uvc_daemon *g_uvcd;

char *get_log_buf(void);
int enable_zoom(void);

#include "utils.h"
#include "vc_if.h"
#include "vc_eu.h"
#include "vc_pu.h"
#include "vc_xu.h"
#include "vc_ct.h"
#include "vc_ot.h"
#include "vs_if.h"
