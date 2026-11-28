#ifndef __IPC_HCI_SOCKET_H__
#define __IPC_HCI_SOCKET_H__

#ifdef __cplusplus
extern "C"
{
#endif

#include "ipc_nimble_port.h"

void ble_transport_socket_register_driver(struct ipc_ble_transport_layer_s* layer);

#ifdef __cplusplus
}
#endif

#endif // __IPC_HCI_SOCKET_H__
