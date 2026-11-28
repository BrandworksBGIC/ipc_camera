#ifndef __IPC_NIMBLE_H__
#define __IPC_NIMBLE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <ipc_std.h>

/*
    Initialize the underlying Bluetooth controller
*/
EXAPI int ipc_nimble_port_init(void);

/*
    Start a thread to handle Bluetooth protocol stack related data
*/
EXAPI int ipc_nimble_start_ble_stack(const char* gap_name, void (*app_ble_sync_cb)(void));

/*
    Stop Bluetooth protocol stack operation, and stop resources initialized by ipc_nimble_port_init interface
*/
EXAPI int ipc_nimble_stop_ble_stack(void);

EXAPI void ipc_nimble_test_scan(ps32 had_recv_scan);

#ifdef __cplusplus
}
#endif

#endif // __IPC_NIMBLE_H__
