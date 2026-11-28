/*
 *  Copyright (C) 2019 Realtek Semiconductor Corp.
 *  All Rights Reserved
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <pthread.h>
#include <rtsavapi.h>
#include <rtscamkit.h>
#include <rtsvideo.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "ipc_alarm.h"
#include "ipc_video.h"
#include "iprt_alarm.h"

#include <rts_nn.h>
#include <rts_nn_log.h>
#include <rts_nn_od.h>
#include <rts_nn_types.h>
#ifndef IPC_ALARM_DETECT_DEBUG
#define IPC_ALARM_DETECT_DEBUG 0
#endif
struct iou_box {
    int left;
    int top;
    int right;
    int bot;
    int width;
    int height;
};

#define IPC_ALARM_AI_IDLE    0
#define IPC_ALARM_AI_ACTIVE  1
/* Allow a loaded inference plus capture scheduling jitter to reach tracking;
 * older results are still rejected to avoid chasing stale boxes. */
#define AI_RESULT_MAX_AGE_MS 1600
#define AI_INFER_IDLE_FPS 1
#define AI_INFER_TRACK_FPS 2
#define AI_INFER_IDLE_INTERVAL_MS (1000 / AI_INFER_IDLE_FPS)
#define AI_INFER_TRACK_INTERVAL_MS (1000 / AI_INFER_TRACK_FPS)
#define AI_FRAME_CHANNELS 3
#define AI_INFER_BUFFER_COUNT 2
#define AI_INFER_INVALID_INDEX (-1)
#define AI_INFER_NORMAL_COOLDOWN_MS 100
#define AI_INFER_SLOW_THRESHOLD_MS 1200
#define AI_INFER_SLOW_BACKOFF_MS 300
#define AI_INFER_NICE_VALUE 3
#define AI_PENDING_MAX_AGE_MS 1500
#define AI_IMAGE_CHANGE_SUSPEND_MS 500
#define AI_IMAGE_CHANGE_REACQUIRE_MS 1500
#define MD_SKIP_FRAMES 5
#define MD_POLL_TIMEOUT_IDLE_MS 20
#define MD_TIMEOUT_LOG_INTERVAL_MS 10000

static struct {
    struct rts_md2_ctrl*  pmd2_ctrl;
    s32                   sensor_width;
    s32                   sensor_height;
    s32                   hd_width;
    s32                   hd_height;
    s32                   sd_width;
    s32                   sd_height;
    f32                   nn_width_scale;
    f32                   nn_height_scale;
    f32                   sensor_width_scale;
    f32                   sensor_height_scale;
    f32                   md_width_scale;
    f32                   md_height_scale;
    s32                   vin_id;
    s32                   vin_chn;
    s32                   vin_buf_num;
    s32                   frame_w;
    s32                   frame_h;
    s32                   fps;
    f32                   alarm_sensitive;
    rts_nn_handle         nn_handle;
    f32                   output_width_scale;
    f32                   output_height_scale;
    s32                   alarm_delay;
    s32                   ai_state;
    u32                   ai_hold_ms;
    u32                   ai_lost_ms;
    u32                   ai_result_max_age_ms;
    u32                   ai_active_frame_cnt;
    u32                   md_poll_interval_active;
    u32                   md_poll_timeout_idle_ms;
    u32                   md_poll_timeout_active_ms;
    u8                    ai_tracking_without_md;
    u64                   ai_active_since_ms;
    u64                   ai_active_until_ms;
    u64                   ai_last_person_ms;
} g_alarm = {
    .hd_width            = 2560,
    .hd_height           = 1440,
    .sd_width            = 640,
    .sd_height           = 360,
    .nn_width_scale      = 10, // Ratio of main stream resolution to NN stream resolution   HD_WIDTH/256 = 10
    .nn_height_scale     = 9,  // HD_HEIGHT/160 = 9, note coordinates are even numbers
    .sensor_width_scale  = 1.0,
    .sensor_height_scale = 1.0,
    .vin_id              = 10,
    .vin_chn             = -1,
    .vin_buf_num         = 2,
    .frame_w             = 256,
    .frame_h             = 160,
    .fps                 = 3,
    .alarm_sensitive     = 0.2,
    .ai_hold_ms          = 3000,
    .ai_lost_ms          = 2000,
    .ai_result_max_age_ms = AI_RESULT_MAX_AGE_MS,
    .md_poll_interval_active = 3,
    .md_poll_timeout_idle_ms = MD_POLL_TIMEOUT_IDLE_MS,
    .md_poll_timeout_active_ms = 10,
    .ai_tracking_without_md = 1,
};

struct ai_infer_task {
    struct rts_md2_cc_info md_cc_info;
    u64                    frame_ms;
    s32                    allow_md_alarm;
    s32                    allow_ai_without_md;
};

static struct {
    pthread_mutex_t               lock;
    pthread_mutex_t               sdk_lock;
    pthread_cond_t                cond;
    pthread_t                     thread;
    s32                           thread_created;
    s32                           thread_run;
    s32                           worker_index;
    s32                           pending_index;
    struct ai_infer_task          task[AI_INFER_BUFFER_COUNT];
    struct rts_av_buffer*         input_buffer[AI_INFER_BUFFER_COUNT];
    struct ipc_plat_alarm_result_s latest_result;
    u64                           latest_result_frame_ms;
    u64                           last_submit_ms;
    u64                           next_infer_earliest_ms;
    u64                           suspend_until_ms;
    s32                           latest_result_ready;
} g_ai_infer = {
    .lock          = PTHREAD_MUTEX_INITIALIZER,
    .sdk_lock      = PTHREAD_MUTEX_INITIALIZER,
    .cond          = PTHREAD_COND_INITIALIZER,
    .worker_index  = AI_INFER_INVALID_INDEX,
    .pending_index = AI_INFER_INVALID_INDEX,
};

#define IOU_THRESH 0

#define OSD_BLOCK_INDEX 0
#define LINE_COLOUR 0xc3
#define LINE_WIDTH 8 // Line width, unit: number of pixels

#define __IOU_MAX(x, y) (((x) > (y)) ? (x) : (y))
#define __IOU_MIN(x, y) (((x) < (y)) ? (x) : (y))

static u64 __get_time_ms(void)
{
    struct timeval tv = { 0 };

    gettimeofday(&tv, NULL);

    return (u64)tv.tv_sec * 1000ULL + (u64)tv.tv_usec / 1000ULL;
}

static void __ms_to_abs_timespec(u64 abs_ms, struct timespec* ts)
{
    ts->tv_sec  = abs_ms / 1000ULL;
    ts->tv_nsec = (abs_ms % 1000ULL) * 1000000ULL;
}

/* g_ai_infer.lock must be held by the caller. */
static s32 __is_ai_suspended(u64 now_ms)
{
    /* Keep the expired deadline as a watermark.  A NN call already running
     * when PTZ motion began may finish after the quiet window; its older frame
     * must still be rejected by the worker. */
    return g_ai_infer.suspend_until_ms > now_ms ? RTS_TRUE : RTS_FALSE;
}

static void __reset_ai_active_state(void)
{
    g_alarm.ai_state            = IPC_ALARM_AI_IDLE;
    g_alarm.ai_active_since_ms  = 0;
    g_alarm.ai_active_until_ms  = 0;
    g_alarm.ai_last_person_ms   = 0;
    g_alarm.ai_active_frame_cnt = 0;
}

static void __wake_ai_active_state(u64 now_ms)
{
    if (g_alarm.ai_state != IPC_ALARM_AI_ACTIVE
        || g_alarm.ai_last_person_ms == 0
        || (g_alarm.ai_lost_ms > 0 && now_ms >= g_alarm.ai_last_person_ms + g_alarm.ai_lost_ms)) {
        g_alarm.ai_last_person_ms   = 0;
        g_alarm.ai_active_frame_cnt = 0;
    }

    g_alarm.ai_state           = IPC_ALARM_AI_ACTIVE;
    g_alarm.ai_active_since_ms = now_ms;
    g_alarm.ai_active_until_ms = now_ms + g_alarm.ai_hold_ms;
}

static void __refresh_ai_active_state(u64 now_ms)
{
    g_alarm.ai_state           = IPC_ALARM_AI_ACTIVE;
    g_alarm.ai_active_since_ms = now_ms;
    g_alarm.ai_last_person_ms  = now_ms;
    g_alarm.ai_active_until_ms = now_ms + g_alarm.ai_hold_ms;
}

static s32 __is_ai_active(u64 now_ms)
{
    if (g_alarm.ai_state != IPC_ALARM_AI_ACTIVE) {
        return RTS_FALSE;
    }

    if (g_alarm.ai_active_until_ms > 0 && now_ms >= g_alarm.ai_active_until_ms) {
        __reset_ai_active_state();
        return RTS_FALSE;
    }

    if (g_alarm.ai_lost_ms > 0 && g_alarm.ai_last_person_ms > 0
        && now_ms >= g_alarm.ai_last_person_ms + g_alarm.ai_lost_ms) {
        __reset_ai_active_state();
        return RTS_FALSE;
    }

    return RTS_TRUE;
}

static float get_odtiny_md_iou(const struct iou_box* r1, const struct iou_box* r2)
{
    int x1, x2, y1, y2;
    int U = 0, I = 0;

    x1 = __IOU_MAX(r1->left, r2->left);
    x2 = __IOU_MIN(r1->right, r2->right);

    y1 = __IOU_MAX(r1->top, r2->top);
    y2 = __IOU_MIN(r1->bot, r2->bot);

    if (x1 >= x2 || y1 >= y2)
        return 0.0;

    I = (float)((x2 - x1) * (y2 - y1));
    U = ((r1->right - r1->left) * (r1->bot - r1->top)) + ((r2->right - r2->left) * (r2->bot - r2->top)) - I;

    return 1.f * I / U;
}

static void make_md_box(const struct rts_md2_cc_info* cc_info, int md_index, struct iou_box* box)
{
    int min_left   = cc_info->cc[md_index].l;
    int min_top    = cc_info->cc[md_index].u;
    int max_right  = cc_info->cc[md_index].r;
    int max_bottom = cc_info->cc[md_index].b;

    box->left   = g_alarm.sensor_width_scale * g_alarm.md_width_scale * min_left;
    box->top    = g_alarm.sensor_height_scale * g_alarm.md_height_scale * min_top;
    box->width  = g_alarm.sensor_width_scale * g_alarm.md_width_scale * (max_right - min_left);
    box->height = g_alarm.sensor_height_scale * g_alarm.md_height_scale * (max_bottom - min_top);
    box->right  = g_alarm.sensor_width_scale * g_alarm.md_width_scale * max_right;
    box->bot    = g_alarm.sensor_height_scale * g_alarm.md_height_scale * max_bottom;
}

static s32 __has_md_overlap(const struct rts_md2_cc_info* cc_info, const struct iou_box* od_box)
{
    struct iou_box md_box = { 0 };
    int   j       = 0;
    float res_iou = 0.0;

    for (j = 0; j < cc_info->cc_len; j++) {
        make_md_box(cc_info, j, &md_box);

        res_iou = get_odtiny_md_iou(&md_box, od_box);
        if (res_iou > IOU_THRESH) {
            return RTS_TRUE;
        }
    }

    return RTS_FALSE;
}

static void __append_alarm_rect(struct ipc_plat_alarm_result_s* result, const struct iou_box* od_box, u16 alarm_type)
{
    if (result->alarm_result_num >= sizeof(result->rect) / sizeof(result->rect[0])) {
        return;
    }

    result->rect[result->alarm_result_num].alarm_type = alarm_type;

    result->rect[result->alarm_result_num].lux = od_box->left;
    result->rect[result->alarm_result_num].luy = od_box->top;
    result->rect[result->alarm_result_num].rdx = od_box->left + od_box->width;
    result->rect[result->alarm_result_num].rdy = od_box->top + od_box->height;

    result->rect[result->alarm_result_num].lux *= g_alarm.output_width_scale;
    result->rect[result->alarm_result_num].luy *= g_alarm.output_height_scale;
    result->rect[result->alarm_result_num].rdx *= g_alarm.output_width_scale;
    result->rect[result->alarm_result_num].rdy *= g_alarm.output_height_scale;

    result->alarm_result_num++;
}

static s32 set_rectangle_parameter(struct ipc_plat_alarm_result_s* result, struct rts_nn_od_res* res, const struct rts_md2_cc_info* md_cc_info,
                                   s32 allow_ai_without_md, s32 allow_md_alarm,
                                   s32 allow_ai_people_output)
{
    int nr_num          = 0;
    int i               = 0;
    s32 ret             = 0;
    s32 person_detected = RTS_FALSE;

    nr_num = res->num;

    struct rts_isp_control ctrl         = { 0 };
    f32                    score_filter = 0.6;

    ret = rts_av_get_isp_ctrl(RTS_ISP_CTRL_ID_IR_MODE, &ctrl);
    if (ret) {
        printf("Error, id: RTS_ISP_CTRL_ID_IR_MODE get isp attr fail, ret = %d\n", ret);
    }

    if (1 == ctrl.current_value) {
        score_filter = 0.7;
    }

    for (i = 0; i < nr_num; i++) {
        if (res->bboxes[i].id == 0) {
            struct iou_box od_box = { 0 };
            s32 has_md_overlap = RTS_FALSE;
            s32 score_passed   = RTS_FALSE;
            u16 alarm_type     = 0;

            od_box.left   = g_alarm.nn_width_scale * res->bboxes[i].x1;
            od_box.top    = g_alarm.nn_height_scale * res->bboxes[i].y1;
            od_box.width  = g_alarm.nn_width_scale * (res->bboxes[i].x2 - res->bboxes[i].x1);
            od_box.height = g_alarm.nn_height_scale * (res->bboxes[i].y2 - res->bboxes[i].y1);
            od_box.right  = g_alarm.nn_width_scale * res->bboxes[i].x2;
            od_box.bot    = g_alarm.nn_height_scale * res->bboxes[i].y2;

            score_passed = res->bboxes[i].score > score_filter;
            if (score_passed && allow_ai_people_output) {
                person_detected = RTS_TRUE;
            }

            if (!allow_ai_people_output) {
                continue;
            }

            has_md_overlap = __has_md_overlap(md_cc_info, &od_box);

            if (allow_ai_people_output && score_passed && (has_md_overlap || allow_ai_without_md)) {
                alarm_type |= IPC_PLAT_ALARM_TYPE_AI_PEOPLE;
            }

            if (has_md_overlap && allow_md_alarm) {
                alarm_type |= IPC_PLAT_ALARM_TYPE_MD;
            }

            if (alarm_type != 0) {
                __append_alarm_rect(result, &od_box, alarm_type);
            }

            if (result->alarm_result_num >= sizeof(result->rect) / sizeof(result->rect[0])) {
                goto exit;
            }
        }
    }
exit:
    return person_detected;
}

static void* __ai_infer_worker(void* arg)
{
    s32 current_nice;
    s32 target_nice;

    (void)arg;
    prctl(PR_SET_NAME, "ai_infer");

    errno        = 0;
    current_nice = getpriority(PRIO_PROCESS, 0);
    target_nice  = current_nice + AI_INFER_NICE_VALUE;
    if (target_nice > 19) {
        target_nice = 19;
    }
    if (errno != 0 || setpriority(PRIO_PROCESS, 0, target_nice) != 0) {
        printf("lower ai_infer priority failed: %s\n", strerror(errno));
    }

    while (RTS_TRUE) {
        struct ai_infer_task           task;
        struct ipc_plat_alarm_result_s result = { 0 };
        struct rts_nn_image            img    = { 0 };
        struct rts_nn_od_res*          res    = NULL;
        s32                            buffer_index;
        s32                            ret;
        s32                            person_detected = RTS_FALSE;
        s32                            ai_result_fresh;
        u32                            cooldown_ms;
        u64                            infer_start_ms;
        u64                            infer_end_ms;
        u64                            infer_cost_ms;
        u64                            result_age_ms;

        pthread_mutex_lock(&g_ai_infer.lock);
        while (g_ai_infer.thread_run) {
            u64 eligible_ms;
            u64 now_ms;
            struct timespec abs_ts;

            if (g_ai_infer.pending_index == AI_INFER_INVALID_INDEX) {
                pthread_cond_wait(&g_ai_infer.cond, &g_ai_infer.lock);
                continue;
            }

            now_ms      = __get_time_ms();
            eligible_ms = g_ai_infer.next_infer_earliest_ms;
            if (g_ai_infer.suspend_until_ms > eligible_ms) {
                eligible_ms = g_ai_infer.suspend_until_ms;
            }
            if (now_ms >= eligible_ms) {
                u64 pending_age_ms = now_ms >= g_ai_infer.task[g_ai_infer.pending_index].frame_ms
                    ? now_ms - g_ai_infer.task[g_ai_infer.pending_index].frame_ms : 0;

                if (pending_age_ms > AI_PENDING_MAX_AGE_MS) {
                    g_ai_infer.pending_index = AI_INFER_INVALID_INDEX;
                    continue;
                }
                break;
            }

            __ms_to_abs_timespec(eligible_ms, &abs_ts);
            pthread_cond_timedwait(&g_ai_infer.cond, &g_ai_infer.lock, &abs_ts);
        }

        if (!g_ai_infer.thread_run) {
            pthread_mutex_unlock(&g_ai_infer.lock);
            break;
        }

        buffer_index             = g_ai_infer.pending_index;
        g_ai_infer.pending_index = AI_INFER_INVALID_INDEX;
        g_ai_infer.worker_index  = buffer_index;
        task                     = g_ai_infer.task[buffer_index];
        pthread_mutex_unlock(&g_ai_infer.lock);

        result.image_width  = g_alarm.sd_width;
        result.image_height = g_alarm.sd_height;
        img.attr.fmt = RTS_NN_RGB_PLANAR;
        img.attr.w   = g_alarm.frame_w;
        img.attr.h   = g_alarm.frame_h;
        img.attr.c   = AI_FRAME_CHANNELS;
        img.virt[0]  = g_ai_infer.input_buffer[buffer_index]->vm_addr;
        img.phy[0]   = g_ai_infer.input_buffer[buffer_index]->phy_addr;

        pthread_mutex_lock(&g_ai_infer.sdk_lock);
        infer_start_ms = __get_time_ms();
        ret = rts_nn_od_run(g_alarm.nn_handle, &img, &res);
        infer_end_ms = __get_time_ms();
        pthread_mutex_unlock(&g_ai_infer.sdk_lock);
        infer_cost_ms   = infer_end_ms - infer_start_ms;
        result_age_ms   = infer_end_ms >= task.frame_ms ? infer_end_ms - task.frame_ms : 0;
        ai_result_fresh = result_age_ms <= g_alarm.ai_result_max_age_ms;

        if (ret || res == NULL) {
            printf("run network failed, ret: %d\n", ret);
        } else if (res->num > 0) {
            person_detected = set_rectangle_parameter(&result, res, &task.md_cc_info,
                task.allow_ai_without_md, task.allow_md_alarm, ai_result_fresh);
        }

        pthread_mutex_lock(&g_ai_infer.lock);
        /* Image motion invalidates coordinates from an already running task. */
        if (g_ai_infer.suspend_until_ms != 0 && task.frame_ms < g_ai_infer.suspend_until_ms) {
            g_ai_infer.latest_result_ready = RTS_FALSE;
        } else {
            if (person_detected) {
                __refresh_ai_active_state(infer_end_ms);
            } else {
                __is_ai_active(infer_end_ms);
            }
            g_ai_infer.latest_result          = result;
            g_ai_infer.latest_result_frame_ms = task.frame_ms;
            g_ai_infer.latest_result_ready    = RTS_TRUE;
        }
        g_ai_infer.worker_index = AI_INFER_INVALID_INDEX;
        cooldown_ms = infer_cost_ms > AI_INFER_SLOW_THRESHOLD_MS
            ? AI_INFER_SLOW_BACKOFF_MS : AI_INFER_NORMAL_COOLDOWN_MS;
        g_ai_infer.next_infer_earliest_ms = infer_end_ms + cooldown_ms;
        pthread_cond_broadcast(&g_ai_infer.cond);
        pthread_mutex_unlock(&g_ai_infer.lock);
    }

    return NULL;
}

static void __free_ai_infer_buffers(void)
{
    s32 i;

    for (i = 0; i < AI_INFER_BUFFER_COUNT; i++) {
        if (!g_ai_infer.input_buffer[i]) {
            continue;
        }
        rts_av_sys_vrm_free(g_ai_infer.input_buffer[i]);
        rts_av_delete_buffer(g_ai_infer.input_buffer[i]);
        g_ai_infer.input_buffer[i] = NULL;
    }
}

static s32 __alloc_ai_infer_buffers(void)
{
    u32 frame_size = g_alarm.frame_w * g_alarm.frame_h * AI_FRAME_CHANNELS;
    s32 i;
    s32 ret;

    for (i = 0; i < AI_INFER_BUFFER_COUNT; i++) {
        g_ai_infer.input_buffer[i] = rts_av_new_buffer(0);
        if (!g_ai_infer.input_buffer[i]) {
            printf("create ai infer buffer[%d] failed\n", i);
            __free_ai_infer_buffers();
            return -1;
        }

        g_ai_infer.input_buffer[i]->length = frame_size;
        ret = rts_av_sys_vrm_alloc(g_ai_infer.input_buffer[i]);
        if (ret != 0) {
            printf("alloc ai infer VRM[%d] failed: %d size=%u\n", i, ret, frame_size);
            rts_av_delete_buffer(g_ai_infer.input_buffer[i]);
            g_ai_infer.input_buffer[i] = NULL;
            __free_ai_infer_buffers();
            return -1;
        }
    }

    return 0;
}

static s32 __start_ai_infer_worker(void)
{
    s32 ret;

    ret = __alloc_ai_infer_buffers();
    if (ret != 0) {
        return -1;
    }

    pthread_mutex_lock(&g_ai_infer.lock);
    g_ai_infer.thread_run          = RTS_TRUE;
    g_ai_infer.worker_index        = AI_INFER_INVALID_INDEX;
    g_ai_infer.pending_index       = AI_INFER_INVALID_INDEX;
    g_ai_infer.latest_result_ready = RTS_FALSE;
    g_ai_infer.last_submit_ms      = 0;
    g_ai_infer.next_infer_earliest_ms = 0;
    g_ai_infer.suspend_until_ms    = 0;
    pthread_mutex_unlock(&g_ai_infer.lock);

    ret = pthread_create(&g_ai_infer.thread, NULL, __ai_infer_worker, NULL);
    if (ret != 0) {
        pthread_mutex_lock(&g_ai_infer.lock);
        g_ai_infer.thread_run = RTS_FALSE;
        pthread_mutex_unlock(&g_ai_infer.lock);
        printf("create ai infer worker failed: %d\n", ret);
        __free_ai_infer_buffers();
        return -1;
    }

    g_ai_infer.thread_created = RTS_TRUE;
    return 0;
}

static void __discard_pending_and_wait_idle(void)
{
    pthread_mutex_lock(&g_ai_infer.lock);
    g_ai_infer.pending_index       = AI_INFER_INVALID_INDEX;
    g_ai_infer.latest_result_ready = RTS_FALSE;
    while (g_ai_infer.worker_index != AI_INFER_INVALID_INDEX) {
        pthread_cond_wait(&g_ai_infer.cond, &g_ai_infer.lock);
    }
    g_ai_infer.latest_result_ready = RTS_FALSE;
    pthread_mutex_unlock(&g_ai_infer.lock);
}

/* PTZ/image motion is frequent and must not wait synchronously for a running
 * NN call.  Drop queued work immediately, allow the current call to finish,
 * and extend a short quiet window.  If tracking was active, retain enough
 * active time to reacquire the target after the image becomes stable. */
static void __defer_ai_for_image_change(void)
{
    u64 now_ms       = __get_time_ms();
    u64 suspend_until_ms = now_ms + AI_IMAGE_CHANGE_SUSPEND_MS;
    u64 reacquire_until_ms = suspend_until_ms + AI_IMAGE_CHANGE_REACQUIRE_MS;

    pthread_mutex_lock(&g_ai_infer.lock);
    if (g_ai_infer.suspend_until_ms < suspend_until_ms) {
        g_ai_infer.suspend_until_ms = suspend_until_ms;
    }
    if (g_ai_infer.next_infer_earliest_ms < suspend_until_ms) {
        g_ai_infer.next_infer_earliest_ms = suspend_until_ms;
    }
    if (g_alarm.ai_state == IPC_ALARM_AI_ACTIVE
        && g_alarm.ai_active_until_ms < reacquire_until_ms) {
        g_alarm.ai_active_until_ms = reacquire_until_ms;
    }
    if (g_alarm.ai_state == IPC_ALARM_AI_ACTIVE
        && g_alarm.ai_last_person_ms != 0) {
        g_alarm.ai_last_person_ms = now_ms;
    }
    g_ai_infer.pending_index       = AI_INFER_INVALID_INDEX;
    g_ai_infer.latest_result_ready = RTS_FALSE;
    g_alarm.alarm_delay            = 2;
    pthread_cond_broadcast(&g_ai_infer.cond);
    pthread_mutex_unlock(&g_ai_infer.lock);
}

static void __stop_ai_infer_worker(void)
{
    if (!g_ai_infer.thread_created) {
        __free_ai_infer_buffers();
        return;
    }

    pthread_mutex_lock(&g_ai_infer.lock);
    g_ai_infer.thread_run    = RTS_FALSE;
    g_ai_infer.pending_index = AI_INFER_INVALID_INDEX;
    pthread_cond_broadcast(&g_ai_infer.cond);
    pthread_mutex_unlock(&g_ai_infer.lock);

    pthread_join(g_ai_infer.thread, NULL);
    g_ai_infer.thread_created = RTS_FALSE;
    __free_ai_infer_buffers();
}

static void __take_latest_ai_result(struct ipc_plat_alarm_result_s* result, u64 now_ms)
{
    pthread_mutex_lock(&g_ai_infer.lock);
    if (g_ai_infer.latest_result_ready) {
        u64 result_age_ms = now_ms >= g_ai_infer.latest_result_frame_ms
            ? now_ms - g_ai_infer.latest_result_frame_ms : 0;

        if (result_age_ms <= g_alarm.ai_result_max_age_ms) {
            *result = g_ai_infer.latest_result;
        }
        g_ai_infer.latest_result_ready = RTS_FALSE;
    }
    pthread_mutex_unlock(&g_ai_infer.lock);
}

static int __start_stream(void)
{
    struct rts_vin_attr   attr = { 0 };
    struct rts_av_profile pro;
    int                   ret = 0;

    attr.vin_buf_num = g_alarm.vin_buf_num;
    attr.vin_id      = g_alarm.vin_id;
    g_alarm.vin_chn  = rts_av_create_vin_chn(&attr);
    if (g_alarm.vin_chn < 0) {
        ret = -1;
        goto err;
    }

    pro.fmt               = RTS_V_FMT_RGB;
    pro.video.width       = g_alarm.frame_w;
    pro.video.height      = g_alarm.frame_h;
    pro.video.numerator   = 1;
    pro.video.denominator = g_alarm.fps;

    ret = rts_av_set_profile(g_alarm.vin_chn, &pro);
    if (ret < 0)
        goto err;

    return 0;

err:
    if (ret)
        printf("%s\n", rts_strerrno(ret));

    return ret;
}

int ivrt_get_alarm_video_chn()
{
    return g_alarm.vin_chn;
}

static void __set_md2_ctrl(struct rts_md2_ctrl* pctrl, struct rts_md2_attr* attr)
{
    pctrl->train_enable     = 1;
    pctrl->train_frames     = 10;
    pctrl->sensitivity      = 7;
    pctrl->back_thd         = 2;
    pctrl->learn_thd        = 248;
    pctrl->forget_thd       = 10;
    pctrl->scene_change_thd = 0.5 * attr->sample.w * attr->sample.h;

    pctrl->max_ar    = 2;
    pctrl->min_ar    = 0.05;
    pctrl->cc_ratio  = 0.000001;
    pctrl->nr_cc_thd = 100;
}

s32 ipc_plat_alarm_init(IPC_PLAT_ALARM_TYPE* support_alarm_type)
{
    struct rts_md2_attr md_attr = { 0 };

    // coverity[MIXED_ENUM_TYPE :SUPPRESS]
    *support_alarm_type = IPC_PLAT_ALARM_TYPE_MD | IPC_PLAT_ALARM_TYPE_AI_PEOPLE;

    int ret;

    // coverity[MIXED_ENUM_TYPE :SUPPRESS]
    struct ipc_plat_video_capability cap = { 0 };

    ipc_plat_video_query_capability(&cap);

    g_alarm.hd_width  = cap.res[IPC_VIDEO_CHN_MAIN].width;
    g_alarm.hd_height = cap.res[IPC_VIDEO_CHN_MAIN].height;
    g_alarm.sd_width  = cap.res[IPC_VIDEO_CHN_SUB].width;
    g_alarm.sd_height = cap.res[IPC_VIDEO_CHN_SUB].height;

    __ipc_plat_video_get_resolution(&g_alarm.sensor_width, &g_alarm.sensor_height);

    g_alarm.nn_width_scale  = (float)g_alarm.hd_width / g_alarm.frame_w;
    g_alarm.nn_height_scale = (float)g_alarm.hd_height / g_alarm.frame_h;

    g_alarm.sensor_width_scale  = (float)g_alarm.hd_width / g_alarm.sensor_width;
    g_alarm.sensor_height_scale = (float)g_alarm.hd_height / g_alarm.sensor_height;

    g_alarm.output_width_scale  = (float)g_alarm.sd_width / g_alarm.hd_width;
    g_alarm.output_height_scale = (float)g_alarm.sd_height / g_alarm.hd_height;

    g_alarm.md_width_scale  = (float)g_alarm.sensor_width / 640;
    g_alarm.md_height_scale = (float)g_alarm.sensor_height / 360;

    /* md2参数 */
    md_attr.sample.x       = 0;
    md_attr.sample.y       = 0;
    md_attr.sample.w       = g_alarm.sensor_width / g_alarm.md_width_scale;
    md_attr.sample.h       = g_alarm.sensor_height / g_alarm.md_height_scale;
    md_attr.sample.scale_x = g_alarm.md_width_scale;
    md_attr.sample.scale_y = g_alarm.md_height_scale;

    // coverity[MIXED_ENUM_TYPE :SUPPRESS]
    md_attr.bin_bits = 0;

    // coverity[MIXED_ENUM_TYPE :SUPPRESS]
    md_attr.nr_bins     = 0;
    md_attr.skip_frames = MD_SKIP_FRAMES;

    ret = rts_av_query_md2(&g_alarm.pmd2_ctrl, &md_attr);
    if (ret) {
        printf("query md2 failed [%d]\n", ret);
        return -1;
    }

    __set_md2_ctrl(g_alarm.pmd2_ctrl, &md_attr);

    // coverity[UNUSED_VALUE :SUPPRESS]
    ret = rts_av_set_md2(g_alarm.pmd2_ctrl);

    struct rts_nn_cfg cfg = { 0 };

    ret = __start_stream();
    if (ret) {
        printf("create video stream failed!\n");
        goto err;
    }

    /* 1. init network: model_name is "odnano" */
    // coverity[DC.STRING_BUFFER :SUPPRESS]
    // coverity[SECURE_CODING :SUPPRESS]
    strcpy(cfg.model_name, "odnano");

    ret = rts_nn_init(&g_alarm.nn_handle, &cfg);
    if (ret) {
        printf("init nn failed: %d\n", ret);
        goto err;
    }
    __reset_ai_active_state();

    ret = __start_ai_infer_worker();
    if (ret) {
        rts_nn_release(&g_alarm.nn_handle);
        g_alarm.nn_handle = NULL;
        goto err;
    }

    return 0;

err:
    RTS_SAFE_RELEASE(g_alarm.pmd2_ctrl, rts_av_release_md2);
    if (g_alarm.vin_chn >= 0) {
        rts_av_destroy_chn(g_alarm.vin_chn);
        g_alarm.vin_chn = -1;
    }
    return -1;
}

s32 ipc_plat_alarm_uninit(void)
{
    __stop_ai_infer_worker();
    __reset_ai_active_state();

    RTS_SAFE_RELEASE(g_alarm.pmd2_ctrl, rts_av_release_md2);

    if (NULL != g_alarm.nn_handle) {
        rts_nn_release(&g_alarm.nn_handle);
        g_alarm.nn_handle = NULL;
    }

    if (g_alarm.vin_chn >= 0) {
        rts_av_destroy_chn(g_alarm.vin_chn);
        g_alarm.vin_chn = -1;
    }

    return 0;
}

s32 ipc_plat_alarm_ctrl(IPC_PLAT_ALARM_CTRL_CMD cmd, vptr arg)
{

    switch (cmd) {
        case IPC_PLAT_ALARM_CTRL_CMD_START: {
            s32 ret = rts_av_enable_chn(g_alarm.vin_chn);
            if (ret != 0)
                return ret;

            ret = rts_av_start_recv(g_alarm.vin_chn);
            if (ret != 0) {
                rts_av_disable_chn(g_alarm.vin_chn);
                return ret;
            }
        } break;
        case IPC_PLAT_ALARM_CTRL_CMD_STOP:
            rts_av_stop_recv(g_alarm.vin_chn);
            rts_av_disable_chn(g_alarm.vin_chn);
            __discard_pending_and_wait_idle();
            pthread_mutex_lock(&g_ai_infer.lock);
            __reset_ai_active_state();
            g_ai_infer.last_submit_ms = 0;
            g_ai_infer.next_infer_earliest_ms = 0;
            g_ai_infer.suspend_until_ms = 0;
            pthread_mutex_unlock(&g_ai_infer.lock);
            break;
        case IPC_PLAT_ALARM_CTRL_CMD_SET_SENSITIVITY:
            g_alarm.alarm_sensitive = *(pf32)arg;
            break;
        case IPC_PLAT_ALARM_CTRL_CMD_NOTICE_IMAGE_CHANGING:
            __defer_ai_for_image_change();
            break;
        case IPC_PLAT_ALARM_CTRL_CMD_FRAME_RATE_CTRL_NEEDED:
            if (arg) {
                *(u32*)arg = g_alarm.fps;
            }
            break;
        default:
            break;
    }
    return 0;
}

s32 ipc_plat_alarm_recv_result(struct ipc_plat_alarm_result_s* result, s32 timeout_ms)
{
    static u64 last_md_timeout_log_ms;
    int ret = 0;
    s32 md_triggered = RTS_FALSE;
    s32 need_run_ai;
    s32 need_poll_md = RTS_TRUE;
    s32 md_timeout_ms = 0;
    s32 was_ai_active;
    s32 ai_suspended;
    s32 copy_index;
    u32 poll_interval;
    u32 infer_interval_ms;
    u32 frame_size = g_alarm.frame_w * g_alarm.frame_h * AI_FRAME_CHANNELS;
    u64 now_ms = __get_time_ms();
    u64 frame_ms;
    struct rts_md2_result md_res = { 0 };
    struct rts_av_buffer* buffer = NULL;

    memset(result, 0, sizeof(struct ipc_plat_alarm_result_s));
    result->image_width  = g_alarm.sd_width;
    result->image_height = g_alarm.sd_height;
    __take_latest_ai_result(result, now_ms);

    pthread_mutex_lock(&g_ai_infer.lock);
    ai_suspended = __is_ai_suspended(now_ms);
    was_ai_active = !ai_suspended && __is_ai_active(now_ms);
    if (ai_suspended) {
        need_poll_md = RTS_FALSE;
    } else if (was_ai_active) {
        poll_interval = g_alarm.md_poll_interval_active > 0 ? g_alarm.md_poll_interval_active : 1;
        g_alarm.ai_active_frame_cnt++;
        if (g_alarm.ai_last_person_ms > 0 && now_ms < g_alarm.ai_last_person_ms + g_alarm.ai_lost_ms) {
            need_poll_md = RTS_FALSE;
        } else {
            need_poll_md = g_alarm.ai_active_frame_cnt == 1
                || ((g_alarm.ai_active_frame_cnt - 1) % poll_interval) == 0;
            md_timeout_ms = need_poll_md ? g_alarm.md_poll_timeout_active_ms : 0;
        }
    } else {
        g_alarm.ai_active_frame_cnt = 0;
        md_timeout_ms = g_alarm.md_poll_timeout_idle_ms;
    }
    pthread_mutex_unlock(&g_ai_infer.lock);

    /* Keep the connected components required by IPC's MD overlap alarms,
     * without requesting the unused full motion map. */
    md_res.flags = RTS_MD2_RESULT_FL_ENABLE_POST_PROCESS | RTS_MD2_RESULT_FL_ENABLE_CC_INFO
        | RTS_MD2_RESULT_FL_ENABLE_CC_FILTER;

    /* Poll before dequeuing VIN, and never wait behind NN for SDK resources. */
    if (need_poll_md && pthread_mutex_trylock(&g_ai_infer.sdk_lock) != 0) {
        need_poll_md = RTS_FALSE;
    }
    if (need_poll_md) {
        ret = rts_av_poll_md2(g_alarm.pmd2_ctrl, md_timeout_ms);
        if (ret == RTS_FALSE) {
            u64 log_ms = __get_time_ms();
            if (last_md_timeout_log_ms == 0 || log_ms < last_md_timeout_log_ms
                || log_ms >= last_md_timeout_log_ms + MD_TIMEOUT_LOG_INTERVAL_MS) {
                printf("poll md2 timeout state=%d timeout=%d\n", was_ai_active, md_timeout_ms);
                last_md_timeout_log_ms = log_ms;
            }
        } else if (ret < 0) {
            printf("poll md2 failed ret=%d\n", ret);
        } else {
            ret = rts_av_get_md2_result(g_alarm.pmd2_ctrl, &md_res);
            if (ret < 0) {
                printf("get md2 result failed ret=%d\n", ret);
            } else {
                md_triggered = md_res.motion_cnt > 0;
            }
        }
        pthread_mutex_unlock(&g_ai_infer.sdk_lock);
    }

    now_ms = __get_time_ms();
    pthread_mutex_lock(&g_ai_infer.lock);
    ai_suspended = __is_ai_suspended(now_ms);
    if (!ai_suspended && md_triggered) {
        __wake_ai_active_state(now_ms);
    }
    need_run_ai = !ai_suspended && (md_triggered || __is_ai_active(now_ms));
    pthread_mutex_unlock(&g_ai_infer.lock);

    ret = rts_av_recv_block(g_alarm.vin_chn, &buffer, timeout_ms);
    if (ret != 0) {
        return -1;
    }
    if (!buffer) {
        return 0;
    }
    frame_ms = __get_time_ms();

    if (need_run_ai) {
        pthread_mutex_lock(&g_ai_infer.lock);
        infer_interval_ms = g_alarm.ai_state == IPC_ALARM_AI_ACTIVE
            ? AI_INFER_TRACK_INTERVAL_MS : AI_INFER_IDLE_INTERVAL_MS;

        if (!__is_ai_suspended(frame_ms) && (g_ai_infer.last_submit_ms == 0
            || frame_ms >= g_ai_infer.last_submit_ms + infer_interval_ms)) {
            if (!buffer->vm_addr || buffer->length < frame_size) {
                printf("invalid ai frame buffer src_len=%u need=%u\n", buffer->length, frame_size);
            } else {
                /* Only the latest pending frame is retained; the worker owns
                 * the other slot and never owns a VIN buffer. */
                if (g_ai_infer.worker_index == 0) {
                    copy_index = 1;
                } else if (g_ai_infer.worker_index == 1) {
                    copy_index = 0;
                } else if (g_ai_infer.pending_index != AI_INFER_INVALID_INDEX) {
                    copy_index = g_ai_infer.pending_index;
                } else {
                    copy_index = 0;
                }
                memcpy(g_ai_infer.input_buffer[copy_index]->vm_addr, buffer->vm_addr, frame_size);
                g_ai_infer.input_buffer[copy_index]->bytesused = frame_size;
                ret = rts_av_sys_vrm_flush_cache(g_ai_infer.input_buffer[copy_index]);
                if (ret != 0) {
                    if (g_ai_infer.pending_index == copy_index) {
                        g_ai_infer.pending_index = AI_INFER_INVALID_INDEX;
                    }
                    printf("flush ai infer buffer[%d] failed: %d\n", copy_index, ret);
                } else {
                    g_ai_infer.task[copy_index].md_cc_info = md_res.cc_info;
                    g_ai_infer.task[copy_index].frame_ms = frame_ms;
                    g_ai_infer.task[copy_index].allow_md_alarm = g_alarm.alarm_delay <= 0;
                    g_ai_infer.task[copy_index].allow_ai_without_md
                        = (g_alarm.ai_state == IPC_ALARM_AI_ACTIVE) && g_alarm.ai_tracking_without_md;
                    g_ai_infer.pending_index = copy_index;
                    /* Preserve a 2 fps cadence with the 3 fps capture source. */
                    if (g_ai_infer.last_submit_ms == 0
                        || frame_ms > g_ai_infer.last_submit_ms + infer_interval_ms * 2) {
                        g_ai_infer.last_submit_ms = frame_ms;
                    } else {
                        g_ai_infer.last_submit_ms += infer_interval_ms;
                    }
                    if (g_alarm.alarm_delay > 0) {
                        g_alarm.alarm_delay--;
                    }
                    pthread_cond_signal(&g_ai_infer.cond);
                }
            }
        }
        pthread_mutex_unlock(&g_ai_infer.lock);
    }

    rts_av_put_buffer(buffer);
    return 0;
}

s32 ipc_plat_alarm_release_result(struct ipc_plat_alarm_result_s* result)
{
    return 0;
}