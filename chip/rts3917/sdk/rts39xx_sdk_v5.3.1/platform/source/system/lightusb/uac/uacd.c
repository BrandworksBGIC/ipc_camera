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
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <linux/fs.h>
#include "uacd.h"

struct rts_amixer_info {
	long cur;
	long min;
	long max;
};

struct rts_uac_amixer_info {
	long min;
	long max;
	long res;
};

struct topology {
	snd_pcm_t *capture_handle;
	snd_pcm_hw_params_t *cap_hw_params;
	snd_pcm_t *playback_handle;
	snd_pcm_hw_params_t *play_hw_params;
	struct rts_uac_amixer_info capture_info;
};

static int event_loop = 1;
static int stream_loop;
static int mute_enable;
static struct topology tp;
static int volume_def = 67;

static snd_hctl_elem_t *rts_amixer_init(int card, char *ctl_name)
{
	int err;
	char card_name[16];
	snd_hctl_t *hctl;
	snd_ctl_elem_id_t *id;
	snd_hctl_elem_t *elem;

	sprintf(card_name, "hw:%d", card);
	snd_ctl_elem_id_alloca(&id);

	err = snd_hctl_open(&hctl, card_name, 0);
	if (err < 0) {
		printf("failed to open card %d\n", card);
		return NULL;
	}

	err = snd_hctl_load(hctl);
	if (err < 0) {
		printf("failed to load card %d\n", card);
		return NULL;
	}

	snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
	snd_ctl_elem_id_set_name(id, ctl_name);

	elem = snd_hctl_find_elem(hctl, id);
	if (!elem)
		printf("failed to find control: %s\n", ctl_name);

	return elem;
}

static int rts_amixer_check_type(snd_ctl_elem_info_t *info)
{
	snd_ctl_elem_type_t type = snd_ctl_elem_info_get_type(info);

	switch (type) {
	case SND_CTL_ELEM_TYPE_BOOLEAN:
	case SND_CTL_ELEM_TYPE_INTEGER:
	case SND_CTL_ELEM_TYPE_ENUMERATED:
		break;
	default:
		printf("unsupport control type\n");
		return -1;
	}

	return 0;
}

static int rts_amixer_handle_info(snd_hctl_elem_t *elem,
	struct rts_amixer_info *amixer_info, int flag)
{
	int err, idx;
	snd_ctl_elem_info_t *info;
	snd_ctl_elem_value_t *control;
	snd_ctl_elem_type_t type;

	if (!elem || !amixer_info)
		return -1;

	snd_ctl_elem_info_alloca(&info);
	err = snd_hctl_elem_info(elem, info);
	if (err < 0) {
		printf("failed to get info\n");
		return err;
	}

	err = rts_amixer_check_type(info);
	if (err < 0)
		return err;

	type = snd_ctl_elem_info_get_type(info);
	switch (type) {
	case SND_CTL_ELEM_TYPE_BOOLEAN:
		amixer_info->min = 0;
		amixer_info->max = 1;
		break;
	case SND_CTL_ELEM_TYPE_INTEGER:
		amixer_info->min = snd_ctl_elem_info_get_min(info);
		amixer_info->max = snd_ctl_elem_info_get_max(info);
		break;
	case SND_CTL_ELEM_TYPE_ENUMERATED:
		amixer_info->min = 0;
		amixer_info->max = snd_ctl_elem_info_get_items(info) - 1;
		break;
	default:
		printf("unsupport control type\n");
		return -1;
	}

	if (flag == RTS_AMIXER_GET_VALUE_RANGE_FLAG)
		return 0;

	snd_ctl_elem_value_alloca(&control);
	err = snd_hctl_elem_read(elem, control);
	if (err < 0) {
		printf("failed to read value\n");
		return err;
	}

	if (flag == RTS_AMIXER_SET_VALUE_FLAG) {
		long cur;

		if (amixer_info->cur > amixer_info->max)
			amixer_info->cur = amixer_info->max;
		if (amixer_info->cur < amixer_info->min)
			amixer_info->cur = amixer_info->min;

		cur = amixer_info->cur;
		for (idx = 0; idx < snd_ctl_elem_info_get_count(info); idx++) {
			if (type == SND_CTL_ELEM_TYPE_BOOLEAN)
				snd_ctl_elem_value_set_boolean(control, idx,
								cur);
			else if (type == SND_CTL_ELEM_TYPE_INTEGER)
				snd_ctl_elem_value_set_integer(control, idx,
								cur);
			else if (type == SND_CTL_ELEM_TYPE_ENUMERATED)
				snd_ctl_elem_value_set_enumerated(control, idx,
								cur);
		}

		err = snd_hctl_elem_write(elem, control);
		if (err < 0) {
			printf("failed to write value\n");
			return err;
		}
	}

	if (type == SND_CTL_ELEM_TYPE_BOOLEAN)
		amixer_info->cur = snd_ctl_elem_value_get_boolean(control, 0);
	else if (type == SND_CTL_ELEM_TYPE_INTEGER)
		amixer_info->cur = snd_ctl_elem_value_get_integer(control, 0);
	else if (type == SND_CTL_ELEM_TYPE_ENUMERATED)
		amixer_info->cur =
				snd_ctl_elem_value_get_enumerated(control, 0);

	return 0;
}

static void rts_amixer_free(snd_hctl_elem_t *elem)
{
	snd_hctl_t *hctl = NULL;

	if (elem) {
		hctl = snd_hctl_elem_get_hctl(elem);
		if (hctl)
			snd_hctl_close(hctl);
	}
}

static int rts_amixer_set_value(int card, char *ctl_name, long value)
{
	int ret = 0;
	snd_hctl_elem_t *elem = NULL;
	struct rts_amixer_info amixer_info;

	elem = rts_amixer_init(card, ctl_name);
	if (!elem) {
		ret = -1;
		goto out;
	}

	memset(&amixer_info, 0, sizeof(struct rts_amixer_info));
	amixer_info.cur = value;
	ret = rts_amixer_handle_info(elem, &amixer_info,
			RTS_AMIXER_SET_VALUE_FLAG);

out:
	rts_amixer_free(elem);
	return ret;
}

static int rts_audio_set_capture_volume(int uac_vol)
{
	long cur;
	long base = (-RTS_VOLUME_MIN) * RTS_AMIXER_CAPTURE_STEP;

	if (uac_vol & 0x8000) {
		if (uac_vol < tp.capture_info.min)
			uac_vol = tp.capture_info.min;
	} else {
		if (uac_vol > tp.capture_info.max)
			uac_vol = tp.capture_info.max;
	}

	if (uac_vol & 0x8000)
		cur = (uac_vol - 1 - 0xFFFF) / tp.capture_info.res + base;
	else
		cur = uac_vol / tp.capture_info.res + base;

	return rts_amixer_set_value(RLX_CARD_NUMBER,
		RTS_AMIXER_CAPTURE_VOL, cur);
}

static int rts_audio_capture_mute(int mute)
{
	return rts_amixer_set_value(RLX_CARD_NUMBER,
		RTS_AMIXER_CAPTURE_MUTE, mute);
}

static int init_audio_params(snd_pcm_t **handle,
	snd_pcm_hw_params_t **hw_params, int dir)
{
	int ret;
	snd_pcm_stream_t stream = SND_PCM_STREAM_CAPTURE;
	int pcm_format = SND_PCM_FORMAT_S16_LE;
	int pcm_channels = CHANNELS;
	char *pcm_name = RLX_CARD;
	unsigned int pcm_rate = SAMPLE_RATE;
	unsigned int pcm_periodtime = RTS_AUDIO_PERIOD_TIME_DEFAULT;
	unsigned int pcm_buffertime = RTS_AUDIO_BUFFER_TIME_MAX;

	if (dir == DIR_PLAYBACK) {
		pcm_name = UAC_CARD;
		stream = SND_PCM_STREAM_PLAYBACK;
	}

	ret = snd_pcm_open(handle, pcm_name, stream, 0);
	if (ret < 0) {
		printf("err: snd_pcm_open\n");
		return ret;
	}

	ret = snd_pcm_hw_params_malloc(hw_params);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_malloc\n");
		return ret;
	}

	ret = snd_pcm_hw_params_any(*handle, *hw_params);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_any\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_access(*handle, *hw_params,
					   SND_PCM_ACCESS_RW_INTERLEAVED);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_access\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_format(*handle, *hw_params,
					   pcm_format);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_format\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_rate_near(*handle, *hw_params,
					      &pcm_rate, 0);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_rate_near\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_channels(*handle, *hw_params,
					     pcm_channels);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_channels\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_period_time_near(*handle, *hw_params,
						 &pcm_periodtime, 0);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_periods_near\n");
		return ret;
	}

	ret = snd_pcm_hw_params_set_buffer_time_near(*handle, *hw_params,
						     &pcm_buffertime, 0);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params_set_buffer_size_near\n");
		return ret;
	}

	ret = snd_pcm_hw_params(*handle, *hw_params);
	if (ret < 0) {
		printf("err: snd_pcm_hw_params\n");
		return ret;
	}
	return 0;
}

static void program_quit(int sig)
{
	event_loop = 0;
	stream_loop = 0;
}

static void *capture_thread(void *arg)
{
	int i, ret, length, read_frame;
	char *buffer = NULL;
	snd_pcm_uframes_t latency;
	snd_pcm_uframes_t pcm_periodsize;

	prctl(PR_SET_NAME, "audio-capture");

	while (event_loop) {
		if (!stream_loop) {
			usleep(1000);
			continue;
		}
		ret = init_audio_params(&tp.playback_handle,
			&tp.play_hw_params, DIR_PLAYBACK);
		if (ret < 0)
			goto out;

		ret = init_audio_params(&tp.capture_handle,
			&tp.cap_hw_params, DIR_CAPTURE);
		if (ret < 0)
			goto out;

		snd_pcm_hw_params_get_period_size(tp.cap_hw_params,
						&pcm_periodsize, 0);

		length = pcm_periodsize * CHANNELS * FORMAT;
		buffer = (char *)calloc(1, length);

		memset(buffer, 0, length);
		snd_pcm_writei(tp.playback_handle, buffer, pcm_periodsize);

		while (stream_loop) {
			ret = snd_pcm_readi(tp.capture_handle,
					buffer, pcm_periodsize);
			if (ret < 0) {
				if (ret == -EPIPE) {
					snd_pcm_prepare(tp.capture_handle);
					continue;
				} else {
					printf("snd_pcm_readi: %d\n", ret);
					break;
				}
			}
			read_frame = ret;

			latency = snd_pcm_avail(tp.capture_handle);
			if (latency >= pcm_periodsize * 3) {
				for (i = 0; i < latency / pcm_periodsize; i++)
					snd_pcm_readi(tp.capture_handle,
						buffer, pcm_periodsize);
			}

			if (!stream_loop)
				break;

			ret = snd_pcm_writei(tp.playback_handle,
				buffer, read_frame);
			if (ret < 0) {
				switch (ret) {
				case -EIO:
					snd_pcm_prepare(tp.playback_handle);
					break;
				case -EPIPE:
					snd_pcm_prepare(tp.playback_handle);
					/**
					 * Should write twice,
					 * once is not enough.
					 */
					snd_pcm_writei(tp.playback_handle,
						buffer, read_frame);
					snd_pcm_writei(tp.playback_handle,
						buffer, read_frame);
					break;
				default:
					printf("snd_pcm_writei: %d\n", ret);
					goto out;
				}
			}
		}
out:
		if (buffer) {
			free(buffer);
			buffer = NULL;
		}

		snd_pcm_close(tp.playback_handle);
		snd_pcm_close(tp.capture_handle);
	}

	program_quit(0);
	return NULL;
}

static int rts_uac_set_value(snd_hctl_t *handle, char *ctrl_name, long val)
{
	snd_ctl_elem_id_t *id;
	snd_hctl_elem_t *elem;
	struct rts_amixer_info amixer_info = {0};

	snd_ctl_elem_id_alloca(&id);
	snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
	snd_ctl_elem_id_set_name(id, ctrl_name);

	elem = snd_hctl_find_elem(handle, id);
	if (!elem)
		printf("failed to find control: %s\n", ctrl_name);

	amixer_info.cur = val;
	return rts_amixer_handle_info(elem, &amixer_info,
					RTS_AMIXER_SET_VALUE_FLAG);
}

static int rts_uac_get_value(snd_hctl_elem_t *elem, long *val)
{
	struct rts_amixer_info amixer_info = {0};
	int ret = 0;

	ret = rts_amixer_handle_info(elem, &amixer_info,
				RTS_AMIXER_GET_VALUE_FLAG);
	if (ret < 0)
		return ret;

	*val = amixer_info.cur;
	return 0;
}

static int element_callback(snd_hctl_elem_t *elem, unsigned int mask)
{
	snd_ctl_elem_id_t *id;
	long value;
	int ret = 0;

	if (!(mask & SND_CTL_EVENT_MASK_VALUE))
		return 0;

	snd_ctl_elem_id_alloca(&id);
	snd_hctl_elem_get_id(elem, id);

	if ((snd_ctl_elem_id_get_interface(id) ==
		SND_CTL_ELEM_IFACE_PCM) && (!strcasecmp(
		snd_ctl_elem_id_get_name(id), UAC_PLAYBACK_RATE))) {
		ret = rts_uac_get_value(elem, &value);
		if (ret < 0)
			return ret;
		stream_loop = !!value;
		return 0;
	}

	if (snd_ctl_elem_id_get_interface(id) == SND_CTL_ELEM_IFACE_MIXER) {
		if (!strcasecmp(snd_ctl_elem_id_get_name(id),
					UAC_PLAYBACK_VOL)) {
			ret = rts_uac_get_value(elem, &value);
			if (ret < 0)
				return ret;
			rts_audio_set_capture_volume(value);
		} else if (!strcasecmp(snd_ctl_elem_id_get_name(id),
					UAC_PLAYBACK_MUTE)) {
			ret = rts_uac_get_value(elem, &value);
			if (ret < 0)
				return ret;
			mute_enable = !!value;
			rts_audio_capture_mute(mute_enable);
		}
	}

	return 0;
}

static void *event_thread(void *arg)
{
	snd_hctl_t *handle;
	snd_hctl_elem_t *helem;
	char card_name[16];
	int err;

	prctl(PR_SET_NAME, "audio-event");

	sprintf(card_name, "hw:%d", UAC_CARD_NUMBER);
	err = snd_hctl_open(&handle, card_name, 0);
	if (err < 0) {
		printf("Control open error: %s\n", snd_strerror(err));
		return NULL;
	}
	err = snd_hctl_load(handle);
	if (err < 0) {
		printf("Control build error: %s\n", snd_strerror(err));
		goto out;
	}
	rts_amixer_set_value(RLX_CARD_NUMBER, RTS_AMIXER_CAPTURE_VOL,
			volume_def);
	rts_uac_set_value(handle, UAC_PLAYBACK_VOL, volume_def);

	for (helem = snd_hctl_first_elem(handle); helem;
			helem = snd_hctl_elem_next(helem))
		snd_hctl_elem_set_callback(helem, element_callback);

	while (event_loop) {
		int res = snd_hctl_wait(handle, -1);

		if (res >= 0) {
			res = snd_hctl_handle_events(handle);
			if (res < 0)
				printf("ERR: %s (%d)\n",
						snd_strerror(res), res);
		}
		usleep(1000);
	}
out:
	snd_hctl_close(handle);
	handle = NULL;
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_t event_tid, capture_tid;

	signal(SIGINT, program_quit);

	pthread_create(&event_tid, NULL, event_thread, NULL);
	pthread_create(&capture_tid, NULL, capture_thread, NULL);

	pthread_join(capture_tid, NULL);
	pthread_join(event_tid, NULL);

	return 0;
}
