#ifndef __IPC_NIMBLE_PORT_H__
#define __IPC_NIMBLE_PORT_H__

#ifdef __cplusplus
extern "C"
{
#endif

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syscfg/syscfg.h>
#include <sysinit/sysinit.h>
#include <unistd.h>

#include "nimble/hci_common.h"
#include "nimble/nimble_npl.h"
#include "nimble/transport.h"
#include "os/os_mbuf.h"
#include "os/os_mempool.h"

#include <ipc_std.h>

#define HCI_H4_NONE 0x00
#define HCI_H4_CMD 0x01
#define HCI_H4_ACL 0x02
#define HCI_H4_EVT 0x04
#define HCI_H4_ISO 0x05

struct ipc_ble_transport_layer_s {
    void (*ble_transport_ll_init)(void);
    void (*ble_transport_ll_deinit)(void);
    int (*ble_transport_to_ll_acl_impl)(struct os_mbuf* om);
    int (*ble_transport_to_ll_cmd_impl)(void* buf);
};

#ifdef __cplusplus
}
#endif

#endif // __IPC_NIMBLE_PORT_H__
