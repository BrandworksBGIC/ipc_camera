/*
 * Licensed to the Apache Software Foundation (ASF) under one
 * or more contributor license agreements.  See the NOTICE file
 * distributed with this work for additional information
 * regarding copyright ownership.  The ASF licenses this file
 * to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance
 * with the License.  You may obtain a copy of the License at
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
 * KIND, either express or implied.  See the License for the
 * specific language governing permissions and limitations
 * under the License.
 */

#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/prctl.h>

#include "host/ble_hs.h"
#include "nimble/hci_common.h"
#include "nimble/nimble_npl.h"
#include "nimble/nimble_port.h"
#include "nimble/transport.h"
#include "os/os.h"
#include "os/os_mbuf.h"
#include "os/os_mempool.h"
#include "sysinit/sysinit.h"
#if NIMBLE_CFG_CONTROLLER
#include "controller/ble_ll.h"
#endif

#include "ipc_hci_socket.h"
#include "ipc_nimble.h"
#include "ipc_nimble_port.h"

#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "services/gap/ble_svc_gap.h"

#include "ipc_core.h"

static struct ble_npl_eventq g_eventq_dflt;
static struct ipc_ble_transport_layer_s _g_transport_layer = { 0 };
static pthread_mutex_t g_ble_stack_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t       g_ble_stack_thread;
static s32             g_ble_stack_thread_created;
static struct ble_npl_event g_ble_stop_event;

extern void os_msys_init(void);
extern void os_mempool_module_init(void);

static int null_ble_transport_to_ll_acl_impl(struct os_mbuf* om)
{
    printf("Bluetooth not supported\r\n");
    os_mbuf_free_chain(om);
    return 0;
}

static int null_ble_transport_to_ll_cmd_impl(void* buf)
{
    printf("Bluetooth not supported\r\n");
    ble_transport_free(buf);
    return 0;
}

static void null_ble_transport_ll_init(void)
{
    printf("Bluetooth not supported\r\n");
}

static void null_ble_transport_ll_deinit(void)
{
    printf("Bluetooth not supported\r\n");
}

int ble_transport_to_ll_acl_impl(struct os_mbuf* om)
{
    return _g_transport_layer.ble_transport_to_ll_acl_impl(om);
}

int ble_transport_to_ll_cmd_impl(void* buf)
{
    return _g_transport_layer.ble_transport_to_ll_cmd_impl(buf);
}

void ble_transport_ll_init(void)
{
    _g_transport_layer.ble_transport_ll_init        = null_ble_transport_ll_init;
    _g_transport_layer.ble_transport_ll_deinit      = null_ble_transport_ll_deinit;
    _g_transport_layer.ble_transport_to_ll_acl_impl = null_ble_transport_to_ll_acl_impl;
    _g_transport_layer.ble_transport_to_ll_cmd_impl = null_ble_transport_to_ll_cmd_impl;

    ble_transport_socket_register_driver(&_g_transport_layer);

    _g_transport_layer.ble_transport_ll_init();

    printf("%s\n", __func__);
}

void nimble_port_init(void)
{
    /* Initialize default event queue */
    ble_npl_eventq_init(&g_eventq_dflt);
    /* Initialize the global memory pool */
    os_mempool_module_init();
    os_msys_init();
    /* Initialize transport */
    ble_transport_init();
    /* Initialize the host */
    ble_transport_hs_init();

#if NIMBLE_CFG_CONTROLLER
#ifndef RIOT_VERSION
    hal_timer_init(5, NULL);
    os_cputime_init(32768);
#endif
#endif

    /* Initialize the controller */
    ble_transport_ll_init();
}

void nimble_port_run(void)
{
    struct ble_npl_event* ev;

    while (1) {
        ev = ble_npl_eventq_get(&g_eventq_dflt, BLE_NPL_TIME_FOREVER);
        ble_npl_event_run(ev);
    }
}

struct ble_npl_eventq* nimble_port_get_dflt_eventq(void)
{
    return &g_eventq_dflt;
}

#if NIMBLE_CFG_CONTROLLER
void nimble_port_ll_task_func(void* arg)
{
    extern void ble_ll_task(void*);

    ble_ll_task(arg);
}
#endif

static void ble_task_exit(struct ble_npl_event* ev)
{
    _g_transport_layer.ble_transport_ll_deinit();

    printf("BLE stack stopped!\n");

    pthread_exit(0);
}

static void* nimble_host_stack(void* param)
{

    struct ble_npl_event* ev;

    prctl(PR_SET_NAME, "ble_stack");

    while (1) {
        ev = ble_npl_eventq_get(nimble_port_get_dflt_eventq(), BLE_NPL_TIME_FOREVER);
        if (ev) {
            ble_npl_event_run(ev);
        }
    }

    return NULL;
}

EXAPI int ipc_nimble_port_init(void)
{
    nimble_port_init();
    ble_att_set_preferred_mtu(96);
    return 0;
}

EXAPI int ipc_nimble_start_ble_stack(const char* gap_name, void (*app_ble_sync_cb)(void))
{
    pthread_attr_t attr;
    s32 ret;

    pthread_mutex_lock(&g_ble_stack_lock);
    if (g_ble_stack_thread_created) {
        pthread_mutex_unlock(&g_ble_stack_lock);
        return 0;
    }

    ble_hs_cfg.sync_cb = app_ble_sync_cb;

    if (gap_name) {
        ble_svc_gap_device_name_set(gap_name);
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);
    ret = pthread_create(&g_ble_stack_thread, &attr, nimble_host_stack, NULL);
    pthread_attr_destroy(&attr);
    if (ret == 0) {
        g_ble_stack_thread_created = 1;
    }
    pthread_mutex_unlock(&g_ble_stack_lock);

    return ret;
}

EXAPI int ipc_nimble_stop_ble_stack(void)
{
    s32 ret;

    /* The exit event is consumed by ble_stack. Keep the thread joinable so
     * this function returns only after the HCI socket has been closed and no
     * NimBLE code can access the Bluetooth driver any more. */
    pthread_mutex_lock(&g_ble_stack_lock);
    if (!g_ble_stack_thread_created) {
        pthread_mutex_unlock(&g_ble_stack_lock);
        return 0;
    }

    if (pthread_equal(pthread_self(), g_ble_stack_thread)) {
        pthread_mutex_unlock(&g_ble_stack_lock);
        return EDEADLK;
    }

    ble_npl_event_init(&g_ble_stop_event, ble_task_exit, NULL);
    ble_npl_eventq_put(&g_eventq_dflt, &g_ble_stop_event);

    ret = pthread_join(g_ble_stack_thread, NULL);
    if (ret == 0) {
        g_ble_stack_thread_created = 0;
        memset(&g_ble_stack_thread, 0, sizeof(g_ble_stack_thread));
    }
    pthread_mutex_unlock(&g_ble_stack_lock);

    /* Keep bluetooth and rtk_btusb loaded for the process lifetime. Runtime
     * module removal raced with HCI close callbacks and caused execution from
     * already-unloaded rtk_btusb text. */
    return ret;
}
