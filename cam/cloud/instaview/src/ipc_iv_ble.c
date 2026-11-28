
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include "ipc_middleware.h"
#include "ipc_iv_ble.h"
#include "ipc_nimble.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "services/ans/ble_svc_ans.h"
#include "services/dis/ble_svc_dis.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "services/ias/ble_svc_ias.h"
#include "services/lls/ble_svc_lls.h"
#include "services/tps/ble_svc_tps.h"
#include "iv_interface.h"


struct ble_smt_cfg_ctrl {
    int ble_run_flag;
    char device_name[32];
    const char* manufacturer;
    const char* device_id;
    uint8_t atbm_ble_status;
    uint16_t ble_conn_handle;
    uint16_t blesmt_indicate_handle;
    int do_ap_scan;
    char ssid[33];              // Wi-Fi SSID
    char password[64];          // Wi-Fi password
    char region[5];             // Region ID
    char session_key[65];       // Session key
    char environment[5];        // Environment (prod/test)
    int wifi_config_thread_created;
    int wifi_config_pending;
    time_t last_wifi_write_time;
};
static uint8_t own_addr_type;
enum atbm_ble_status_flag {
    ATBM_BLE_STATUS_IDLE      = 0,
    ATBM_BLE_STATUS_ADVERTISE = 1,
    ATBM_BLE_STATUS_CONNECT   = 2,
};

static struct ble_smt_cfg_ctrl ble_ctrl;

/* Instaview custom GATT attribute UUIDs */
/* {e04fd024-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_svc_search_service_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x24, 0xd0, 0x4f, 0xe0);

/* {e04fd025-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_wifi_scan_write_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x25, 0xd0, 0x4f, 0xe0);

/* {e04fd026-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_wifi_scan_read_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x26, 0xd0, 0x4f, 0xe0);

/* {e04fd027-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_svc_config_service_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x27, 0xd0, 0x4f, 0xe0);

/* {e04fd028-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_config_ssid_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x28, 0xd0, 0x4f, 0xe0);

/* {e04fd029-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_config_password_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x29, 0xd0, 0x4f, 0xe0);

/* {e04fd02a-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_config_sessionkey_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x2a, 0xd0, 0x4f, 0xe0);

/* {e04fd02b-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_config_env_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x2b, 0xd0, 0x4f, 0xe0);

/* {e04fd02c-e85b-11cf-a937-08002b2ec713} */
const ble_uuid128_t gatt_svr_chr_config_region_uuid =
    BLE_UUID128_INIT(0x13, 0xc7, 0x2e, 0x2b, 0x00, 0x08, 0x37, 0xa9,
                     0xcf, 0x11, 0x5b, 0xe8, 0x2c, 0xd0, 0x4f, 0xe0);
static int ble_svc_dis_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg)
{
    uint16_t uuid = ble_uuid_u16(ctxt->chr->uuid);
    const char* info;
    int rc = 0;

    printf("ble_svc_dis_access uuid [0x%04x] called\n", uuid);
    switch (uuid) {
        case BLE_SVC_DIS_CHR_UUID16_MANUFACTURER_NAME:
            info = ble_ctrl.manufacturer;
            break;
        case BLE_SVC_DIS_CHR_UUID16_MODEL_NUMBER:
            info = ble_ctrl.device_name;
            break;
        case BLE_SVC_DIS_CHR_UUID16_SYSTEM_ID:
            info = ble_ctrl.device_id;
            break;
        default:
            info = NULL;
            rc   = BLE_ATT_ERR_UNLIKELY;
    }
    if (NULL != info) {
        rc = os_mbuf_append(ctxt->om, info, strlen(info));
        if (0 != rc) {
            rc = BLE_ATT_ERR_INSUFFICIENT_RES;
        }
    }
    return rc;
}

static int ble_svc_gatt_notify_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt,
                                      void* arg)
{
    char uuid[40];
    char* puuid;

    puuid = ble_uuid_to_str(ctxt->chr->uuid, uuid);
    printf("ble_svc_gatt_notify_access uuid [%s] called\n", puuid);
    return 0;
}

static int gatt_svr_chr_write(struct os_mbuf* om, uint16_t min_len, uint16_t max_len, void* dst, uint16_t* len)
{
    uint16_t om_len;
    int rc;

    om_len = OS_MBUF_PKTLEN(om);
    if (om_len < min_len || om_len > max_len) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    rc = ble_hs_mbuf_to_flat(om, dst, max_len, len);
    if (0 != rc) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    return 0;
}

static int ble_svc_gatt_write_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt,
                                     void* arg)
{
    int rc = 0;
    char uuid[40];
    char *puuid;
    uint8_t data[255 + 1];
    uint16_t len;

    puuid = ble_uuid_to_str(ctxt->chr->uuid, uuid);
    printf("ble_svc_gatt_write_access uuid [%s] called\n", puuid);
    memset(data, 0, sizeof(data));
    len = 0;
    rc = gatt_svr_chr_write(ctxt->om, 0, 255, data, &len);
    if (0 != rc) {
        goto exit1;
    }

    if (len == 1 && data[0] == 0x31) {
        printf("Wi-Fi scan command received, starting Wi-Fi search\r\n");

        // Set the flag to trigger a Wi-Fi scan
        ble_ctrl.do_ap_scan = 1;
    } else {
        printf("Invalid data for Wi-Fi scan command\n");
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
exit1:
    return rc;
}

static vptr wifi_config_pt(vptr arg)
{
    s32 rc;

    while (ble_ctrl.ble_run_flag && ble_ctrl.wifi_config_pending) {
        if (time(NULL) - ble_ctrl.last_wifi_write_time >= 2) {
            break;
        }
        ipc_msleep(200);
    }

    if (!ble_ctrl.ble_run_flag) {
        ble_ctrl.wifi_config_thread_created = 0;
        ble_ctrl.wifi_config_pending = 0;
        return NULL;
    }

    rc = iv_sdk_config_wifi_by_ble(ble_ctrl.ssid, ble_ctrl.password, ble_ctrl.session_key, ble_ctrl.environment, ble_ctrl.region);
    printf("BLE Wi-Fi configuration result: %d\n", rc);
    if (rc == 0) {
        ble_ctrl.ble_run_flag = 0;
        ble_gap_adv_stop();
        ipc_sleep(1);
    }

    ble_ctrl.wifi_config_thread_created = 0;
    ble_ctrl.wifi_config_pending = 0;

    return NULL;
}

static int ble_copy_text_field(char* dst, size_t dst_size, const uint8_t* src, uint16_t src_len, const char* field_name)
{
    if (src_len >= dst_size) {
        printf("BLE %s is too long: %u (max %zu)\n", field_name, src_len, dst_size - 1);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    memset(dst, 0, dst_size);
    memcpy(dst, src, src_len);
    return 0;
}

static int ble_svc_gatt_wifi_write_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    char uuid[40];
    uint8_t data[256] = {0};
    uint16_t len = 0;
    int rc = 0;

    // Get and print the UUID
    ble_uuid_to_str(ctxt->chr->uuid, uuid);
    printf("Received write request for UUID: %s\n", uuid);

    // Read data from the buffer
    rc = gatt_svr_chr_write(ctxt->om, 0, sizeof(data), data, &len);
    if (rc != 0) {
        printf("Error: Failed to write characteristic, rc = %d\n", rc);
        return rc;
    }

    if (strcmp(uuid, "e04fd028-e85b-11cf-a937-08002b2ec713") == 0) {
        rc = ble_copy_text_field(ble_ctrl.ssid, sizeof(ble_ctrl.ssid), data, len, "SSID");
        if (rc != 0) return rc;
        printf("Updated SSID: %s\n", ble_ctrl.ssid);

    } else if (strcmp(uuid, "e04fd029-e85b-11cf-a937-08002b2ec713") == 0) {
        rc = ble_copy_text_field(ble_ctrl.password, sizeof(ble_ctrl.password), data, len, "password");
        if (rc != 0) return rc;
        printf("Updated Wi-Fi password\n");

    } else if (strcmp(uuid, "e04fd02c-e85b-11cf-a937-08002b2ec713") == 0) {
        rc = ble_copy_text_field(ble_ctrl.region, sizeof(ble_ctrl.region), data, len, "region");
        if (rc != 0) return rc;
        printf("Updated Region: %s\n", ble_ctrl.region);

    } else if (strcmp(uuid, "e04fd02a-e85b-11cf-a937-08002b2ec713") == 0) {
        rc = ble_copy_text_field(ble_ctrl.session_key, sizeof(ble_ctrl.session_key), data, len, "session key");
        if (rc != 0) return rc;
        printf("Updated session key\n");

    } else if (strcmp(uuid, "e04fd02b-e85b-11cf-a937-08002b2ec713") == 0) {
        rc = ble_copy_text_field(ble_ctrl.environment, sizeof(ble_ctrl.environment), data, len, "environment");
        if (rc != 0) return rc;
        printf("Updated Environment: %s\n", ble_ctrl.environment);

    } else {
        printf("Error: Unknown UUID: %s\n", uuid);
        return BLE_ATT_ERR_INVALID_HANDLE;
    }

    ble_ctrl.wifi_config_pending = 1;
    ble_ctrl.last_wifi_write_time = time(NULL);
    if (!ble_ctrl.wifi_config_thread_created) {
        ble_ctrl.wifi_config_thread_created = 1;
        rc = ipc_create_thread("ble_wifi_config", wifi_config_pt, NULL, 256 * 1024, 0);
        if (rc != IPC_SUCCESS) {
            ble_ctrl.wifi_config_thread_created = 0;
            ble_ctrl.wifi_config_pending = 0;
            printf("Failed to create BLE Wi-Fi configuration thread: %d\n", rc);
            return BLE_ATT_ERR_INSUFFICIENT_RES;
        }
    }

    return 0;
}



static const struct ble_gatt_svc_def gatt_svr_svcs[] = {
	 {
        // Service: Device Information
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(BLE_SVC_DIS_UUID16),
        .characteristics =(struct ble_gatt_chr_def[]){
                {
                    // Characteristic: * Manufacturer name
                    .uuid = BLE_UUID16_DECLARE(BLE_SVC_DIS_CHR_UUID16_MANUFACTURER_NAME),
                    .access_cb = ble_svc_dis_access,
                    .flags = BLE_GATT_CHR_F_READ,
                    .arg = &ble_ctrl,
                },
                {
                    // Characteristic: Model number string
                    .uuid = BLE_UUID16_DECLARE(BLE_SVC_DIS_CHR_UUID16_MODEL_NUMBER),
                    .access_cb = ble_svc_dis_access,
                    .flags = BLE_GATT_CHR_F_READ,
                    .arg = &ble_ctrl,
                },
                {
                    // Characteristic: Model number string
                    .uuid = BLE_UUID16_DECLARE(BLE_SVC_DIS_CHR_UUID16_SYSTEM_ID),
                    .access_cb = ble_svc_dis_access,
                    .flags = BLE_GATT_CHR_F_READ,
                    .arg = &ble_ctrl,
                },
                {
                    0,  // No more characteristics in this service
                },
            },
    },
    {
        // // Service: GATT search wifi
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &gatt_svr_svc_search_service_uuid.u,
        .characteristics =(struct ble_gatt_chr_def[]){
                {
                    // Characteristic: * wifi_scan
                    .uuid = &gatt_svr_chr_wifi_scan_write_uuid.u,
                    .access_cb = ble_svc_gatt_write_access,
                    .flags = BLE_GATT_CHR_F_WRITE,
                },
                {
                    // Characteristic: wifi_scan_result
                    .uuid = &gatt_svr_chr_wifi_scan_read_uuid.u,
                    .access_cb = ble_svc_gatt_notify_access,
                    .val_handle = &ble_ctrl.blesmt_indicate_handle,
                    .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ,
                },
                {
                    0,  // No more characteristics in this service
                },
            },
    },{
        // // Service: GATT config wifi
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &gatt_svr_svc_config_service_uuid.u,
        .characteristics =(struct ble_gatt_chr_def[]){
                {
                    // Characteristic: * ssid
                    .uuid = &gatt_svr_chr_config_ssid_uuid.u,
                    .access_cb = ble_svc_gatt_wifi_write_access,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                },
                {
                    // Characteristic: password
                    .uuid = &gatt_svr_chr_config_password_uuid.u,
                    .access_cb = ble_svc_gatt_wifi_write_access,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                },
                {
                    // Characteristic: sessionkey
                    .uuid = &gatt_svr_chr_config_sessionkey_uuid.u,
                    .access_cb = ble_svc_gatt_wifi_write_access,
                    .flags = BLE_GATT_CHR_F_WRITE,
                },
                {
                    // Characteristic: env
                    .uuid = &gatt_svr_chr_config_env_uuid.u,
                    .access_cb = ble_svc_gatt_wifi_write_access,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                },
                {
                    // Characteristic: region
                    .uuid = &gatt_svr_chr_config_region_uuid.u,
                    .access_cb = ble_svc_gatt_wifi_write_access,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                },
                {
                    0,  // No more characteristics in this service
                },
            },
    },
    {
        0,  // No more services
    },
};
static int blesmt_advertise(void);

/* GAP event (advertising event) callback */

static int blesmt_gap_event(struct ble_gap_event* event, void* arg)
{
    switch (event->type)
    {
        case BLE_GAP_EVENT_CONNECT:
            if (0 == event->connect.status) {
                    ble_ctrl.atbm_ble_status = ATBM_BLE_STATUS_CONNECT;
                    ble_att_set_preferred_mtu(255);
                    ble_gattc_exchange_mtu(event->connect.conn_handle, NULL, NULL);
                    printf("connection, handle=%d\n", event->connect.conn_handle);
                    ble_ctrl.ble_conn_handle = event->connect.conn_handle;
                } else {
                    printf("Connection failed; resume advertising\n");
                    blesmt_advertise();
                }
                return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            ble_ctrl.atbm_ble_status = ATBM_BLE_STATUS_IDLE;
            printf("disconnect ble; reason=%d\n", event->disconnect.reason);
            if (0 != ble_ctrl.ble_run_flag) {
                blesmt_advertise();
            }
            return 0;

        default:
            break;
    }

    return 0;
}

static int blesmt_advertise(void)
{
    struct ble_hs_adv_fields fields;
    struct ble_hs_adv_fields adv_fields;
    struct ble_gap_adv_params adv_params;
    int rc;

    // Define manufacturer data
    uint8_t mfg_data[] = { 0xAB, 0xAB, 0xA0 };

    // Define service UUIDs
    static const ble_uuid16_t uuids16_1[] = {
        BLE_UUID16_INIT(0xBBB0),
        BLE_UUID16_INIT(0xBBB1)
    };
    static const ble_uuid16_t uuids16_2[] = {
        BLE_UUID16_INIT(0xCCC0),
        BLE_UUID16_INIT(0xDDD0)
    };

    // Initialize advertising fields
    memset(&fields, 0, sizeof(fields));
    fields.flags                    = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids16                  = (ble_uuid16_t *)uuids16_1;
    fields.num_uuids16              = sizeof(uuids16_1) / sizeof(uuids16_1[0]);
    fields.uuids16_is_complete      = 1;
    fields.name                     = (uint8_t *)ble_ctrl.device_name;
    fields.name_len                 = strlen((char *)fields.name);
    fields.name_is_complete         = 1;
    fields.mfg_data                 = mfg_data;
    fields.mfg_data_len             = sizeof(mfg_data);

    // Configure the advertising packet
    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        printf("Error setting advertisement data; rc=%d\n", rc);
        return rc;
    }

    // Initialize scan response fields
    memset(&adv_fields, 0, sizeof(adv_fields));
    adv_fields.uuids16              = (ble_uuid16_t *)uuids16_2;
    adv_fields.num_uuids16          = sizeof(uuids16_2) / sizeof(uuids16_2[0]);
    adv_fields.uuids16_is_complete  = 1;
    adv_fields.name                 = (uint8_t *)ble_ctrl.device_name;
    adv_fields.name_len             = strlen((char *)adv_fields.name);
    adv_fields.name_is_complete     = 1;
    adv_fields.mfg_data             = mfg_data;
    adv_fields.mfg_data_len         = sizeof(mfg_data);

    // Configure the scan response packet
    rc = ble_gap_adv_rsp_set_fields(&adv_fields);
    if (rc != 0) {
        printf("Error setting advertisement response; rc=%d\n", rc);
        return rc;
    }

    // Set advertising parameters
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    // Start advertising
    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &adv_params, blesmt_gap_event, NULL);
    if (rc == 0) {
        ble_ctrl.atbm_ble_status = ATBM_BLE_STATUS_ADVERTISE;
        printf("BLE advertising started\n");
    } else {
        printf("Error enabling advertisement; rc=%d\n", rc);
    }

    return rc;
}


static s32 ble_smart_gatt_svcs_init(void)
{
    s32 rc = IPC_FAILED;

    printf("ble_smart_gatt_svcs_init called\n");
    ble_svc_gap_init();
    ble_svc_gatt_init();

    /* Count resources and update global counters */
    rc = ble_gatts_count_cfg(gatt_svr_svcs);
    if (rc != 0) {
        return IPC_FAILED;
    }

    /* Add custom service definitions to the global service definition pointer array */
    rc = ble_gatts_add_svcs(gatt_svr_svcs);
    if (rc != 0) {
        return IPC_FAILED;
    }

    rc = ble_svc_gap_device_name_set(ble_ctrl.device_name);
    if (rc != 0) {
        return IPC_FAILED;
    }
    // assert(rc == 0);

    return IPC_SUCCESS;
}


static int gatt_svr_chr_indicate(uint16_t conn_handle, uint16_t chr_val_handle, const char* data, int len)
{
    int rc;
    struct os_mbuf* om;

    om = ble_hs_mbuf_from_flat((void*)data, (uint16_t)len);
    if (NULL == om) {
        printf("ble_hs_mbuf_from_flat fail\n");
        return -1;
    }
    rc = ble_gatts_indicate_custom(conn_handle, chr_val_handle, om);
    if (0 != rc) {
        printf("ble_gatts_indicate_custom fail %d\n", rc);
        return -2;
    }
    return 0;
}


static void ipc_handler_hex_str_to_bin(pv8 dest, size_t dest_size, pcv8 src)
{
    if (dest == NULL || dest_size == 0 || src == NULL) {
        return;
    }

    size_t src_len = strlen(src);
    size_t j = 0;
    for (size_t i = 0; i < src_len && j + 1 < dest_size; i++, j++) {
        if ((src[i] == '\\') && i + 3 < src_len && (src[i + 1] == 'x')) {
            s32 num   = 0;
            v8 tmp[5] = { "0x" };
            strncpy(tmp + 2, src + i + 2, 2);
            sscanf(tmp, "%x", &num);
            dest[j] = num;
            i += 3;
            continue;
        }
        dest[j] = src[i];
    }
    dest[j] = '\0';
    printf("===ssid:%s\n", dest);
}


#define SSID_FIELD_LENGTH 32
#define CHUNK_SIZE 34

static int compare_signal_strength(const void* a, const void* b) {
    const ipc_wifi_info_t* wifi_a = (const ipc_wifi_info_t*)a;
    const ipc_wifi_info_t* wifi_b = (const ipc_wifi_info_t*)b;

    return wifi_b->signal_pct - wifi_a->signal_pct;
}

static void ble_smt_indicate_ap_list(void) {
    ipc_wifi_info_t wifi_info[64];
    int ent_cnt;
    uint8_t data[CHUNK_SIZE];
    int i;

    if (ATBM_BLE_STATUS_CONNECT != ble_ctrl.atbm_ble_status) {
        printf("No BLE app connected for indicating AP list\n");
        return;
    }

    // Scan for Wi-Fi networks
    ent_cnt = ipc_wifi_search(wifi_info, sizeof(wifi_info) / sizeof(wifi_info[0]));

    if (ent_cnt <= 0) {
        printf("No AP found\n");
        // Send an error packet
        memset(data, 0, 9);
        // gatt_svr_chr_indicate(ble_ctrl.ble_conn_handle, ble_ctrl.blesmt_indicate_handle, (char *)data, 9);
        return;
    }

    // Sort by signal strength in descending order
    qsort(wifi_info, ent_cnt, sizeof(ipc_wifi_info_t), compare_signal_strength);

    // Iterate through and send Wi-Fi information
    for (i = 0; i < ent_cnt; i++) {
        if (wifi_info[i].ssid[0] != 0 && wifi_info[i].signal_pct != 0) {
            v8 tmp_ssid[SSID_FIELD_LENGTH] = { 0 };
            ipc_handler_hex_str_to_bin(tmp_ssid, sizeof(tmp_ssid), wifi_info[i].ssid);

            memset(data, 0, CHUNK_SIZE);
            size_t ssid_len = strlen(tmp_ssid);
            if (ssid_len > SSID_FIELD_LENGTH) {
                ssid_len = SSID_FIELD_LENGTH;
            }
            memcpy(data, tmp_ssid, ssid_len);
            data[SSID_FIELD_LENGTH] = wifi_info[i].mode;
            data[SSID_FIELD_LENGTH + 1] = (uint8_t)(wifi_info[i].signal_pct);

            int ret = gatt_svr_chr_indicate(ble_ctrl.ble_conn_handle, ble_ctrl.blesmt_indicate_handle, (char *)data, CHUNK_SIZE);
            if (ret != 0) {
                printf("Error: BLE Indication failed for SSID [%s], ret = %d\n", wifi_info[i].ssid, ret);
            }

            ipc_msleep(500);

            printf("Wi-Fi:SSID:[%s], security:[%02x], signal:[%02x]\n",
                   wifi_info[i].ssid, wifi_info[i].mode, wifi_info[i].signal_pct);
        }
    }
}

static void* ble_smt_cfg_task(void* param)
{
    uint8_t atbm_ble_addr[6];

    ipc_sleep(1);

    blesmt_advertise();

    ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, atbm_ble_addr, NULL);

    printf("pub addr %02x:%02x:%02x:%02x:%02x:%02x\n", atbm_ble_addr[5], atbm_ble_addr[4],
                  atbm_ble_addr[3], atbm_ble_addr[2], atbm_ble_addr[1], atbm_ble_addr[0]);

    while (0 != ble_ctrl.ble_run_flag) {

        ipc_sleep(1);

        if (0 != ble_ctrl.do_ap_scan) {

            ble_smt_indicate_ap_list();

            ble_ctrl.do_ap_scan = 0;
        }
    }

    if (ATBM_BLE_STATUS_ADVERTISE == ble_ctrl.atbm_ble_status) {

        ble_gap_adv_stop();

        printf("<======= ble_gap_adv_stop\r\n");
    }
    else if (ATBM_BLE_STATUS_CONNECT == ble_ctrl.atbm_ble_status) {

        ble_gap_terminate(ble_ctrl.ble_conn_handle, BLE_ERR_REM_USER_CONN_TERM);

        ipc_sleep(1);

        printf("<====== ble_gap_terminate(ble_conn_handle,19);\r\n");
    }
    ble_ctrl.atbm_ble_status = ATBM_BLE_STATUS_IDLE;

    ble_gap_adv_stop();

    ipc_nimble_stop_ble_stack();

    return NULL;
}
static void __app_ble_sync_cb(void)
{
    s32 rc = 0;

    rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        printf("ble_hs_util_ensure_addr failed: %d\n", rc);
        ble_ctrl.ble_run_flag = 0;
        return;
    }

    /* Determine the appropriate Bluetooth address */
    rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        printf("ble_hs_id_infer_auto failed: %d\n", rc);
        ble_ctrl.ble_run_flag = 0;
        return;
    }

    rc = ipc_create_thread("ble_cfg", ble_smt_cfg_task, NULL, 128 * 1024, 0);
    if (rc != IPC_SUCCESS) {
        printf("Failed to create BLE configuration task: %d\n", rc);
        ble_ctrl.ble_run_flag = 0;
    }
}

void ipc_iv_ble_uninit(void)
{
    if (!ble_ctrl.ble_run_flag) {
        return;
    }

    ble_ctrl.ble_run_flag = 0;

    ble_gap_adv_stop();

}

int MFG_EnableBluetooth(int enable) {

    s32 ret = 0;
    ipc_wireless_info_t* wireless_info = ipc_wireless_info_get();

    if (!enable) {
        ipc_iv_ble_uninit();
        return IPC_SUCCESS;
    }

    if (ble_ctrl.ble_run_flag) {
        return IPC_SUCCESS;
    }

    if (wireless_info == NULL || !wireless_info->support_ble) {
        printf("This wireless module does not support BLE\n");
        goto exit1;
    }

    ipc_decrypt_exinfo_p cloud_info = ipc_decrypt_exinfo();
    if (cloud_info == NULL) {
        return IPC_VERIFY_FAILED;
    }

    pv8 model = (pv8)cloud_info->info_ctx;
    pv8 did = model + strlen(model) + 1;
    size_t len = strlen(did);
    v8 last_did[7] = {0};

    if (len > 6) {
        strncpy(last_did, did + len - 6, 6);
        last_did[6] = '\0';
    } else {
        goto exit1;
    }

    // Initialize the BLE control structure
    memset(&ble_ctrl, 0, sizeof(ble_ctrl));

    // Set the device name to IV-<did>
    snprintf(ble_ctrl.device_name, sizeof(ble_ctrl.device_name), "IV-%s", last_did);
    printf("Device name: %s\r\n", ble_ctrl.device_name);
    ble_ctrl.manufacturer    = "GoldenVison";
    ble_ctrl.device_id       = did;
    ble_ctrl.ble_run_flag    = 1;
    ble_ctrl.atbm_ble_status = ATBM_BLE_STATUS_IDLE;
    // Start advertising
    ret = ipc_nimble_port_init();
    if (ret != 0) {
        printf("ipc_nimble_port_init failed: %d\n", ret);
        goto exit1;
    }

    ret = ble_smart_gatt_svcs_init();
    if (IPC_SUCCESS != ret) {
        printf("ble_smart_gatt_svcs_init failed: %d\n", ret);
        goto exit1;
    }

    ret = ipc_nimble_start_ble_stack(NULL, __app_ble_sync_cb);
    if (ret != 0) {
        printf("ipc_nimble_start_ble_stack failed: %d\n", ret);
        goto exit1;
    }

    return IPC_SUCCESS;

exit1:
    ble_ctrl.ble_run_flag = 0;
    return -1;
}
