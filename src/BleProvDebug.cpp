// Diagnostic hooks for BLE provisioning on builds where the precompiled
// protocomm/network_provisioning libraries log only errors. Compiled only with
// -D ONOFRE_BLE_PROV_DEBUG; prints straight to Serial so nothing depends on the
// IDF log level.
#ifdef ONOFRE_BLE_PROV_DEBUG
#include <Arduino.h>
#ifdef ONOFRE_PROTOCOMM_NIMBLE_LOCAL
#include "nimble/nimble/host/include/host/ble_hs.h"
#include "nimble/nimble/host/include/host/ble_gap.h"
#include "nimble/nimble/host/include/host/ble_att.h"
#include "nimble/nimble/host/src/ble_att_priv.h"
#define ONOFRE_DBG_GATT_DUMP 1
#else
// The core's own NimBLE host: its private ATT header is not shipped.
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_att.h"
#endif

static struct ble_gap_event_listener provDebugListener;

// ATT request tracing: linked with -Wl,--wrap=<handler> in debug builds only,
// so every request the central sends is printed before NimBLE serves it.
#define ONOFRE_ATT_TRACE(fn, label)                                                   \
  extern "C" int __real_##fn(uint16_t conn, uint16_t cid, struct os_mbuf **rxom);       \
  extern "C" int __wrap_##fn(uint16_t conn, uint16_t cid, struct os_mbuf **rxom)        \
  {                                                                                     \
    uint8_t raw[24] = {0};                                                              \
    uint16_t len = (rxom && *rxom) ? OS_MBUF_PKTLEN(*rxom) : 0;                         \
    if (len)                                                                            \
      os_mbuf_copydata(*rxom, 0, len < sizeof(raw) ? len : sizeof(raw), raw);           \
    int rc = __real_##fn(conn, cid, rxom);                                              \
    Serial.printf("[ATT] %s len=%u rc=%d data=", label, len, rc);                       \
    for (uint16_t i = 0; i < len && i < sizeof(raw); i++)                               \
      Serial.printf("%02x", raw[i]);                                                    \
    Serial.println();                                                                   \
    return rc;                                                                          \
  }
ONOFRE_ATT_TRACE(ble_att_svr_rx_mtu, "MTU")
ONOFRE_ATT_TRACE(ble_att_svr_rx_find_info, "FIND_INFO")
ONOFRE_ATT_TRACE(ble_att_svr_rx_find_type_value, "FIND_TYPE_VALUE")
ONOFRE_ATT_TRACE(ble_att_svr_rx_read_type, "READ_TYPE")
ONOFRE_ATT_TRACE(ble_att_svr_rx_read, "READ")
ONOFRE_ATT_TRACE(ble_att_svr_rx_read_blob, "READ_BLOB")
ONOFRE_ATT_TRACE(ble_att_svr_rx_read_group_type, "READ_GROUP_TYPE")
ONOFRE_ATT_TRACE(ble_att_svr_rx_write, "WRITE")
ONOFRE_ATT_TRACE(ble_att_svr_rx_write_no_rsp, "WRITE_NO_RSP")
ONOFRE_ATT_TRACE(ble_att_svr_rx_prep_write, "PREP_WRITE")
ONOFRE_ATT_TRACE(ble_att_svr_rx_exec_write, "EXEC_WRITE")

static void printUuid(const ble_uuid_t *uuid)
{
  char buf[BLE_UUID_STR_LEN];
  Serial.print(ble_uuid_to_str(uuid, buf));
}

static int onGapEvent(struct ble_gap_event *event, void *)
{
  switch (event->type)
  {
  case BLE_GAP_EVENT_CONNECT:
  {
    Serial.printf("[BLEDBG] CONNECT status=%d handle=%u\n", event->connect.status, event->connect.conn_handle);
    struct ble_gap_conn_desc desc;
    if (event->connect.status == 0 && ble_gap_conn_find(event->connect.conn_handle, &desc) == 0)
    {
      const uint8_t *a = desc.peer_id_addr.val;
      const uint8_t *o = desc.our_ota_addr.val;
      Serial.printf("[BLEDBG]  peer=%02x:%02x:%02x:%02x:%02x:%02x type=%u ours=%02x:%02x:%02x:%02x:%02x:%02x type=%u itvl=%u bonded=%d enc=%d\n",
                    a[5], a[4], a[3], a[2], a[1], a[0], desc.peer_id_addr.type, o[5], o[4], o[3], o[2], o[1], o[0],
                    desc.our_ota_addr.type, desc.conn_itvl, desc.sec_state.bonded, desc.sec_state.encrypted);
    }
  }
    break;
  case BLE_GAP_EVENT_DISCONNECT:
    Serial.printf("[BLEDBG] DISCONNECT reason=0x%03x handle=%u\n", event->disconnect.reason, event->disconnect.conn.conn_handle);
    break;
  case BLE_GAP_EVENT_MTU:
    Serial.printf("[BLEDBG] MTU %u (handle=%u)\n", event->mtu.value, event->mtu.conn_handle);
    break;
  case BLE_GAP_EVENT_SUBSCRIBE:
    Serial.printf("[BLEDBG] SUBSCRIBE attr=%u notify=%d indicate=%d\n", event->subscribe.attr_handle,
                  event->subscribe.cur_notify, event->subscribe.cur_indicate);
    break;
  case BLE_GAP_EVENT_ENC_CHANGE:
    Serial.printf("[BLEDBG] ENC_CHANGE status=%d (0x%x)\n", event->enc_change.status, event->enc_change.status);
    break;
  case BLE_GAP_EVENT_CONN_UPDATE:
    Serial.printf("[BLEDBG] CONN_UPDATE status=%d\n", event->conn_update.status);
    break;
  case BLE_GAP_EVENT_REPEAT_PAIRING:
    Serial.printf("[BLEDBG] REPEAT_PAIRING\n");
    break;
  case BLE_GAP_EVENT_PASSKEY_ACTION:
    Serial.printf("[BLEDBG] PASSKEY_ACTION %d\n", event->passkey.params.action);
    break;
  case BLE_GAP_EVENT_IDENTITY_RESOLVED:
    Serial.printf("[BLEDBG] IDENTITY_RESOLVED\n");
    break;
  case BLE_GAP_EVENT_ADV_COMPLETE:
    Serial.printf("[BLEDBG] ADV_COMPLETE reason=%d\n", event->adv_complete.reason);
    break;
  default:
    Serial.printf("[BLEDBG] gap event %u\n", event->type);
    break;
  }
  return 0;
}

#ifdef ONOFRE_DBG_GATT_DUMP
// Walk the local ATT table and print every attribute; the 0x2901 user
// descriptions are read back so the endpoint names can be checked.
static void dumpGattTable()
{
  Serial.printf("[BLEDBG] host synced=%d, GATT table:\n", ble_hs_synced());
  int count = 0;
  for (uint16_t handle = 1; handle < 200; handle++)
  {
    struct ble_att_svr_entry *entry = ble_att_svr_find_by_handle(handle);
    if (entry == nullptr)
      continue;
    count++;
    Serial.printf("[BLEDBG]  h=%u flags=0x%02x uuid=", handle, entry->ha_flags);
    printUuid(entry->ha_uuid);
    if (ble_uuid_u16(entry->ha_uuid) == 0x2901)
    {
      struct os_mbuf *om = nullptr;
      int rc = ble_att_svr_read_local(handle, &om);
      if (rc == 0 && om != nullptr)
      {
        char text[40] = {0};
        uint16_t len = OS_MBUF_PKTLEN(om);
        os_mbuf_copydata(om, 0, len < sizeof(text) - 1 ? len : sizeof(text) - 1, text);
        os_mbuf_free_chain(om);
        Serial.printf(" desc=\"%s\"", text);
      }
      else
      {
        Serial.printf(" desc read rc=%d", rc);
      }
    }
    Serial.println();
  }
  Serial.printf("[BLEDBG] %d attributes\n", count);
}
#else
static void dumpGattTable() {}
#endif

static void provDebugTask(void *)
{
  vTaskDelay(pdMS_TO_TICKS(4000));
  // A board that already has Wi-Fi never starts the BLE host: registering a
  // listener then faults inside NimBLE.
  if (!ble_hs_is_enabled())
  {
    Serial.println("[BLEDBG] BLE host not running, trace off");
    vTaskDelete(nullptr);
  }
  int rc = ble_gap_event_listener_register(&provDebugListener, onGapEvent, nullptr);
  Serial.printf("[BLEDBG] gap listener rc=%d adv_active=%d\n", rc, ble_gap_adv_active());
  dumpGattTable();
  for (;;)
  {
    vTaskDelay(pdMS_TO_TICKS(30000));
    // Provisioning over: the host is torn down and its state is gone.
    if (!ble_hs_is_enabled())
    {
      Serial.println("[BLEDBG] BLE host stopped, trace off");
      vTaskDelete(nullptr);
    }
    Serial.printf("[BLEDBG] alive adv_active=%d conn=%d\n", ble_gap_adv_active(), ble_gap_conn_active());
  }
}

void bleProvDebugStart()
{
  xTaskCreate(provDebugTask, "bleProvDbg", 4096, nullptr, 1, nullptr);
}
#endif
