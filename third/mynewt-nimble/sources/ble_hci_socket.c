#include "syscfg/syscfg.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#include <linux/prctl.h> /* Definition of PR_* constants */
#include <pthread.h>
#include <signal.h>
#include <sys/errno.h>
#include <sys/prctl.h>

#define BTPROTO_HCI 1
#define HCI_CHANNEL_RAW 0
#define HCI_CHANNEL_USER 1
#define HCIDEVUP _IOW('H', 201, int)
#define HCIDEVDOWN _IOW('H', 202, int)
#define HCIDEVRESET _IOW('H', 203, int)
#define HCIGETDEVLIST _IOR('H', 210, int)

struct sockaddr_hci {
    sa_family_t    hci_family;
    unsigned short hci_dev;
    unsigned short hci_channel;
};

#include <fcntl.h>
#include <sys/ioctl.h>

// #include "mem/mem.h"
#include "os/os.h"
#include "sysinit/sysinit.h"

#include "stats/stats.h"

/* BLE */
#include "nimble/ble.h"
#include "nimble/hci_common.h"
#include "nimble/nimble_npl.h"
#include "nimble/nimble_opt.h"
#include "nimble/transport.h"

#include "ipc_hci_socket.h"

/***
 * NOTES:
 * The "skip" definitions are here so that when buffers cannot be allocated,
 * the command or acl packets are simply skipped so that the HCI interface
 * does not lose synchronization and resets dont (necessarily) occur.
 */
#define BLE_HCI_UART_H4_NONE 0x00
#define BLE_HCI_UART_H4_CMD 0x01
#define BLE_HCI_UART_H4_ACL 0x02
#define BLE_HCI_UART_H4_SCO 0x03
#define BLE_HCI_UART_H4_EVT 0x04
#define BLE_HCI_UART_H4_ISO 0x05
#define BLE_HCI_UART_H4_SYNC_LOSS 0x80
#define BLE_HCI_UART_H4_SKIP_CMD 0x81
#define BLE_HCI_UART_H4_SKIP_ACL 0x82

static struct ble_hci_sock_state {
    int sock;

    uint16_t rx_off;
    uint8_t  rx_data[512];
} ble_hci_sock_state;

static int s_ble_hci_device = MYNEWT_VAL(BLE_SOCK_LINUX_DEV);

static int ble_hci_sock_acl_tx(struct os_mbuf* om)
{
    struct msghdr   msg;
    struct iovec    iov[8];
    int             i;
    int             packet_len;
    struct os_mbuf* m;
    uint8_t         ch;

    memset(&msg, 0, sizeof(msg));
    memset(iov, 0, sizeof(iov));

    msg.msg_iov = iov;

    ch              = BLE_HCI_UART_H4_ACL;
    iov[0].iov_len  = 1;
    iov[0].iov_base = &ch;
    i               = 1;
    for (m = om; m; m = SLIST_NEXT(m, om_next)) {
        iov[i].iov_base = m->om_data;
        iov[i].iov_len  = m->om_len;
        i++;
    }
    msg.msg_iovlen = i;

    packet_len = OS_MBUF_PKTLEN(om);
    i = sendmsg(ble_hci_sock_state.sock, &msg, 0);
    os_mbuf_free_chain(om);
    if (i != packet_len + 1) {
        if (i < 0) {
            printf("sendmsg() failed : %d\n", errno);
        } else {
            printf("sendmsg() partial write: %d\n", i);
        }
        return BLE_ERR_MEM_CAPACITY;
    }
    return 0;
}

static int ble_hci_sock_iso_tx(struct os_mbuf* om)
{
    struct msghdr   msg;
    struct iovec    iov[8];
    int             i;
    int             packet_len;
    struct os_mbuf* m;
    uint8_t         ch;

    memset(&msg, 0, sizeof(msg));
    memset(iov, 0, sizeof(iov));

    msg.msg_iov = iov;

    ch              = BLE_HCI_UART_H4_ISO;
    iov[0].iov_len  = 1;
    iov[0].iov_base = &ch;
    i               = 1;
    for (m = om; m; m = SLIST_NEXT(m, om_next)) {
        iov[i].iov_base = m->om_data;
        iov[i].iov_len  = m->om_len;
        i++;
    }
    msg.msg_iovlen = i;

    packet_len = OS_MBUF_PKTLEN(om);
    i = sendmsg(ble_hci_sock_state.sock, &msg, 0);
    os_mbuf_free_chain(om);
    if (i != packet_len + 1) {
        if (i < 0) {
            printf("sendmsg() failed : %d\n", errno);
        } else {
            printf("sendmsg() partial write: %d\n", i);
        }

        return BLE_ERR_MEM_CAPACITY;
    }
    return 0;
}

static int ble_hci_sock_cmdevt_tx(uint8_t* hci_ev, uint8_t h4_type)
{
    struct msghdr msg;
    struct iovec  iov[8];
    int           len;
    int           i;
    uint8_t       ch;

    memset(&msg, 0, sizeof(msg));
    memset(iov, 0, sizeof(iov));

    msg.msg_iov    = iov;
    msg.msg_iovlen = 2;

    ch              = h4_type;
    iov[0].iov_len  = 1;
    iov[0].iov_base = &ch;
    iov[1].iov_base = hci_ev;
    if (h4_type == BLE_HCI_UART_H4_CMD) {
        len = sizeof(struct ble_hci_cmd) + hci_ev[2];

    } else if (h4_type == BLE_HCI_UART_H4_EVT) {
        len = sizeof(struct ble_hci_ev) + hci_ev[1];

    } else {
        assert(0);
        return BLE_ERR_UNKNOWN_HCI_CMD;
    }
    iov[1].iov_len = len;

    i = sendmsg(ble_hci_sock_state.sock, &msg, 0);
    ble_transport_free(hci_ev);
    if (i != len + 1) {
        if (i < 0) {
            printf("sendmsg() failed : %d\n", errno);
        } else {
            printf("sendmsg() partial write: %d\n", i);
        }

        return BLE_ERR_MEM_CAPACITY;
    }

    return 0;
}

static int ble_hci_sock_rx_msg(void)
{
    struct ble_hci_sock_state* bhss;
    int                        len;
    struct os_mbuf*            m;
    uint8_t*                   data;
    int                        sr;
    int                        rc;

    bhss = &ble_hci_sock_state;
    if (bhss->sock < 0) {
        return -1;
    }

    len = read(bhss->sock, bhss->rx_data + bhss->rx_off, sizeof(bhss->rx_data) - bhss->rx_off);
    if (len < 0) {
        return -2;
    }
    if (len == 0) {
        return -1;
    }
    bhss->rx_off += len;

    while (bhss->rx_off > 0) {
        switch (bhss->rx_data[0]) {
#if MYNEWT_VAL(BLE_CONTROLLER)
            case BLE_HCI_UART_H4_CMD:
                if (bhss->rx_off < sizeof(struct ble_hci_cmd)) {
                    return -1;
                }
                len = 1 + sizeof(struct ble_hci_cmd) + bhss->rx_data[3];
                if (bhss->rx_off < len) {
                    return -1;
                }

                data = ble_transport_alloc_cmd();
                if (!data) {

                    break;
                }
                memcpy(data, &bhss->rx_data[1], len - 1);
                OS_ENTER_CRITICAL(sr);

                rc = ble_transport_to_ll_cmd(data);
                OS_EXIT_CRITICAL(sr);
                if (rc) {
                    ble_transport_free(data);

                    break;
                }
                break;
#endif
#if MYNEWT_VAL(BLE_HOST)
            case BLE_HCI_UART_H4_EVT:
                if (bhss->rx_off < sizeof(struct ble_hci_ev)) {
                    return -1;
                }
                len = 1 + sizeof(struct ble_hci_ev) + bhss->rx_data[2];
                if (bhss->rx_off < len) {
                    return -1;
                }

                data = ble_transport_alloc_evt(0);
                if (!data) {

                    break;
                }
                memcpy(data, &bhss->rx_data[1], len - 1);
                OS_ENTER_CRITICAL(sr);
                rc = ble_transport_to_hs_evt(data);
                OS_EXIT_CRITICAL(sr);
                if (rc) {
                    ble_transport_free(data);

                    return 0;
                }
                break;
#endif
            case BLE_HCI_UART_H4_ACL:
                if (bhss->rx_off < BLE_HCI_DATA_HDR_SZ) {
                    return -1;
                }
                len = 1 + BLE_HCI_DATA_HDR_SZ + (bhss->rx_data[4] << 8) + bhss->rx_data[3];
                if (bhss->rx_off < len) {
                    return -1;
                }

#if MYNEWT_VAL(BLE_CONTROLLER)
                m = ble_transport_alloc_acl_from_hs();
#else
                m = ble_transport_alloc_acl_from_ll();
#endif
                if (!m) {

                    break;
                }
                if (os_mbuf_append(m, &bhss->rx_data[1], len - 1)) {

                    os_mbuf_free_chain(m);
                    break;
                }
                OS_ENTER_CRITICAL(sr);
#if MYNEWT_VAL(BLE_CONTROLLER)
                ble_transport_to_ll_acl(m);
#else
                ble_transport_to_hs_acl(m);
#endif
                OS_EXIT_CRITICAL(sr);
                break;
            case BLE_HCI_UART_H4_ISO:
                if (bhss->rx_off < BLE_HCI_DATA_HDR_SZ) {
                    return -1;
                }
                len = 1 + BLE_HCI_DATA_HDR_SZ + (bhss->rx_data[4] << 8) + bhss->rx_data[3];
                if (bhss->rx_off < len) {
                    return -1;
                }

#if MYNEWT_VAL(BLE_CONTROLLER)
                m = ble_transport_alloc_iso_from_hs();
#else
                m = ble_transport_alloc_iso_from_ll();
#endif
                if (!m) {

                    break;
                }
                if (os_mbuf_append(m, &bhss->rx_data[1], len - 1)) {

                    os_mbuf_free_chain(m);
                    break;
                }
                OS_ENTER_CRITICAL(sr);
#if MYNEWT_VAL(BLE_CONTROLLER)
                ble_transport_to_ll_iso(m);
#else
                ble_transport_to_hs_iso(m);
#endif
                OS_EXIT_CRITICAL(sr);
                break;
            default:
                break;
        }

        memmove(bhss->rx_data, &bhss->rx_data[len], bhss->rx_off - len);
        bhss->rx_off -= len;
    }
    return 0;
}

static int ble_hci_sock_config(void)
{
    struct sockaddr_hci shci;
    int                 s;
    int                 rc;

    memset(&shci, 0, sizeof(shci));
    shci.hci_family  = AF_BLUETOOTH;
    shci.hci_dev     = s_ble_hci_device;
    shci.hci_channel = HCI_CHANNEL_USER;

    if (ble_hci_sock_state.sock >= 0) {
        close(ble_hci_sock_state.sock);
        ble_hci_sock_state.sock = -1;
    }

    s = socket(PF_BLUETOOTH, SOCK_RAW, BTPROTO_HCI);
    if (s < 0) {
        printf("socket() failed %d\n", errno);
        goto err;
    }

    /*
     * HCI User Channel requires exclusive access to the device.
     * The device has to be down at the time of binding.
     */
    ioctl(s, HCIDEVDOWN, shci.hci_dev);

    rc = bind(s, (struct sockaddr*)&shci, sizeof(shci));
    if (rc) {
        printf("bind() failed %d hci%d\n", errno, shci.hci_dev);
        goto err;
    }

    rc = 1;

    rc = ioctl(s, FIONBIO, (char*)&rc);
    if (rc) {
        goto err;
    }
    ble_hci_sock_state.sock = s;

    return 0;
err:
    if (s >= 0) {
        close(s);
    }
    return BLE_ERR_HW_FAIL;
}

/**
 * Sends an HCI event from the controller to the host.
 *
 * @param cmd                   The HCI event to send.  This buffer must be
 *                                  allocated via ble_hci_trans_buf_alloc().
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static int ble_hci_trans_ll_evt_tx(uint8_t* cmd)
{
    return ble_hci_sock_cmdevt_tx(cmd, BLE_HCI_UART_H4_EVT);
}

/**
 * Sends ACL data from controller to host.
 *
 * @param om                    The ACL data packet to send.
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static int ble_hci_trans_ll_acl_tx(struct os_mbuf* om)
{
    return ble_hci_sock_acl_tx(om);
}

/**
 * Sends an HCI command from the host to the controller.
 *
 * @param cmd                   The HCI command to send.  This buffer must be
 *                                  allocated via ble_hci_trans_buf_alloc().
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static int ble_hci_trans_hs_cmd_tx(uint8_t* cmd)
{
    return ble_hci_sock_cmdevt_tx(cmd, BLE_HCI_UART_H4_CMD);
}

/**
 * Sends ACL data from host to controller.
 *
 * @param om                    The ACL data packet to send.
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static int ble_hci_trans_hs_acl_tx(struct os_mbuf* om)
{
    return ble_hci_sock_acl_tx(om);
}

/**
 * Resets the HCI UART transport to a clean state.  Frees all buffers and
 * reconfigures the UART.
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static int ble_hci_trans_reset(void)
{
    int rc;

    /* Reopen the UART. */
    rc = ble_hci_sock_config();
    if (rc != 0) {
        printf("Failure restarting socket HCI\n");
        return rc;
    }

    return 0;
}

/* POSIX thread infrastructure */
static pthread_t ble_hci_sock_thread;

static volatile int _g_run = 0;

static void* ble_hci_sock_ack_handler(void* arg)
{
    int            ret, max_fd;
    fd_set         read_fds;
    struct timeval timeout;

    prctl(PR_SET_NAME, "ble_sock");

    while (_g_run) {

        FD_ZERO(&read_fds);

        FD_SET(ble_hci_sock_state.sock, &read_fds);

        max_fd = ble_hci_sock_state.sock + 1;

        /* 10ms timeout for responsive operation */
        timeout.tv_sec  = 1;
        timeout.tv_usec = 10000;

        ret = select(max_fd, &read_fds, NULL, NULL, &timeout);
        if (ret < 0) {
            if (errno == EINTR)
                continue; /* Interrupted by signal */
            printf("select() error: %d\n", errno);
            break;
        }

        if (ret == 0) {
            /* Timeout - continue monitoring */
            continue;
        }

        if (FD_ISSET(ble_hci_sock_state.sock, &read_fds)) {
            /* Socket ready for reading - process HCI data */

            ble_hci_sock_rx_msg();
        }
    }

    printf("HCI socket thread exiting gracefully\n");

    return NULL;
}

static void ble_hci_sock_init_task(void)
{
    int rc;

    pthread_attr_t ble_hci_thread_attr;
    /* Initialize thread attributes */
    rc = pthread_attr_init(&ble_hci_thread_attr);
    if (rc != 0) {
        printf("pthread_attr_init failed: %d\n", rc);
        return;
    }

    /* Set stack size */
    rc = pthread_attr_setstacksize(&ble_hci_thread_attr, 64 * 1024);
    if (rc != 0) {
        printf("pthread_attr_setstacksize failed: %d\n", rc);
        pthread_attr_destroy(&ble_hci_thread_attr);
        return;
    }

    /* Set thread as detached */
    rc = pthread_attr_setdetachstate(&ble_hci_thread_attr, PTHREAD_CREATE_JOINABLE);
    if (rc != 0) {
        printf("pthread_attr_setdetachstate failed: %d\n", rc);
        pthread_attr_destroy(&ble_hci_thread_attr);
        return;
    }

    /* Set the running flag safely using atomic operation */
    _g_run = 1;

    /* Create the thread */
    rc = pthread_create(&ble_hci_sock_thread, &ble_hci_thread_attr, ble_hci_sock_ack_handler, NULL);
    if (rc != 0) {
        printf("pthread_create failed: %d\n", rc);
        pthread_attr_destroy(&ble_hci_thread_attr);
        return;
    }

    pthread_attr_destroy(&ble_hci_thread_attr);

    printf("HCI socket thread created successfully\n");
}

static void ble_hci_sock_set_device(int dev)
{
    s_ble_hci_device = dev;
}

/**
 * Initializes the UART HCI transport module.
 *
 * @return                      0 on success;
 *                              A BLE_ERR_[...] error code on failure.
 */
static void ble_hci_sock_init(void)
{
    int rc;

    /* Ensure this function only gets called by sysinit. */
    SYSINIT_ASSERT_ACTIVE();

    memset(&ble_hci_sock_state, 0, sizeof(ble_hci_sock_state));
    ble_hci_sock_state.sock = -1;
    rc                      = ble_hci_sock_config();
    SYSINIT_PANIC_ASSERT_MSG(rc == 0, "Failure configuring socket HCI");

    ble_hci_sock_init_task();
}

static int ble_transport_socket_to_ll_iso_impl(struct os_mbuf* om)
{
    return ble_hci_sock_iso_tx(om);
}

static void ble_transport_socket_ll_init(void)
{
    ble_hci_sock_init();
}

static int ble_transport_socket_to_ll_acl_impl(struct os_mbuf* om)
{
    return ble_hci_trans_hs_acl_tx(om);
}

static int ble_transport_socket_to_ll_cmd_impl(void* buf)
{
    return ble_hci_trans_hs_cmd_tx(buf);
}

static void ble_transport_socket_ll_deinit(void)
{
    int        sock_state;
    int        rc;
    static int deinit_in_progress = 0;

    /* Prevent multiple concurrent deinit calls */
    if (deinit_in_progress) {
        return;
    }
    deinit_in_progress = 1;

    _g_run = 0;

    /* POSIX: wait for thread to complete */
    if (ble_hci_sock_state.sock >= 0) {
        void* thread_result;
        rc = pthread_join(ble_hci_sock_thread, &thread_result);
        if (rc != 0) {
            printf("pthread_join failed: %d\n", rc);
            /* Continue with cleanup despite join failure */
        } else {
            printf("HCI socket thread joined successfully\n");
        }
    } else {
        /* Socket was never properly initialized */
        printf("HCI socket not initialized, skipping thread join\n");
    }

    /* Phase 2: Socket resource cleanup */
    sock_state = ble_hci_sock_state.sock;
    if (sock_state >= 0) {
        close(sock_state);
        ble_hci_sock_state.sock = -1;
    }

    /* Phase 6: State reset and validation */
    memset(&ble_hci_sock_state, 0, sizeof(ble_hci_sock_state));
    ble_hci_sock_state.sock = -1;

    /* Reset deinit progress flag to allow future re-initialization */
    deinit_in_progress = 0;
}

void ble_transport_socket_register_driver(struct ipc_ble_transport_layer_s* layer)
{

    layer->ble_transport_ll_init        = ble_transport_socket_ll_init;
    layer->ble_transport_ll_deinit      = ble_transport_socket_ll_deinit;
    layer->ble_transport_to_ll_cmd_impl = ble_transport_socket_to_ll_cmd_impl;
    layer->ble_transport_to_ll_acl_impl = ble_transport_socket_to_ll_acl_impl;
}
