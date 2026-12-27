#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp32s3/rom/miniz.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <esp_heap_caps.h>
#include "ble_packet.h"

#include "ble_protocol.h"
#include "ble_server.h"
#include "loop_wake.h"
#include "deadline.h"
#include "power_stats.h"
#include "radio_policy.h"

namespace {
BleServer::Delivery g_delivery = nullptr;

NimBLEServer *g_server = nullptr;
NimBLECharacteristic *g_rxChar = nullptr;
NimBLECharacteristic *g_ackChar = nullptr;
NimBLECharacteristic *g_requestChar = nullptr;

SemaphoreHandle_t g_mutex = nullptr;

struct ReassemblyState {
    bool active = false;
    uint16_t msgId = 0;
    uint16_t nextChunk = 0;
    uint16_t chunkTotal = 0;
    uint32_t totalLen = 0;
    uint32_t expectedCrc32 = 0;
    Sync::Body buffer;
    size_t used = 0;

    void reset() {
        active = false;
        msgId = 0;
        nextChunk = 0;
        chunkTotal = 0;
        totalLen = 0;
        expectedCrc32 = 0;
        buffer.reset();
        used = 0;
    }
};

struct CompletedMessage {
    bool ready = false;
    uint16_t msgId = 0;
    uint16_t chunkTotal = 0;
    uint32_t expectedCrc32 = 0;
    uint32_t completedAt = 0;
    uint32_t generation = 0;
    Sync::Body payload;
    size_t length = 0;
};

struct PendingAck {
    bool ready = false;
    std::string json;
};

struct ConnectionEvent {
    bool changed = false;
    bool connected = false;
    uint16_t connHandle = 0;
    uint16_t mtu = 23;
    std::string peerAddr;
    int dropHandle = -1;
};

ReassemblyState g_rx;
CompletedMessage g_completed;
PendingAck g_pendingAck;
// Only a hint. Ownership, ordering, CRC and admission stay inside poll().
RadioPolicy::Inbox g_work;
ConnectionEvent g_connEvent;
std::atomic<uint32_t> g_generation{0};
std::atomic<uint16_t> g_connHandle{0xffff};
std::atomic<uint32_t> g_lastActivityMs{0}, g_lastBulkMs{0};
std::atomic<bool> g_connLowPower{false};
std::atomic<bool> g_lowPower{false};
RadioPolicy::Advertising g_advertising;
// NimBLE callbacks count GATT payloads. Only the presenter submits ACKs.
std::atomic<uint32_t> g_rxChunks{0}, g_rxBytes{0};
uint32_t g_acks = 0, g_ackBytes = 0;
void linkState(Energy::Link state) { Energy::counts().link.change(millis(), state); }

// updateConnParams() only requests a change. Sample the negotiated GAP
// descriptor after settling, on an existing poll (never a separate wake).
void observeLink(uint32_t now, bool newLink) {
    static uint32_t checkedAt = 0;
    static uint16_t handle = 0xffff, interval = 0, latency = 0, timeout = 0;
    static bool idle = false;
    static RadioPolicy::GapReview review;

    const auto current = g_connHandle.load();
    const bool requested = g_connLowPower.load();
    if (newLink || current != handle || requested != idle) {
        review.start();
        handle = current;
        idle = requested;
        checkedAt = now;
        interval = 0;
        return;
    }
    if (handle == 0xffff || now - checkedAt < (interval && !review.suspect ? 30000u : 1000u))
        return;
    checkedAt = now;
    auto info = g_server->getPeerIDInfo(handle);
    if (!info.getConnInterval() || info.getConnHandle() != handle || g_connHandle.load() != handle)
        return; // Lost the connection while sampling; never report a fictitious zero.
    if (review.check(now, idle, info.getConnInterval()) && g_connHandle.load() == handle &&
        g_connLowPower.load() && now - g_lastActivityMs.load() >= 2500) {
        g_server->updateConnParams(handle, 80, 160, 4, 600);
        Serial.println("[BLE] Persistent short idle interval; one bounded GAP retry");
        interval = 0;
    }
    if (interval == info.getConnInterval() && latency == info.getConnLatency() &&
        timeout == info.getConnTimeout())
        return;
    interval = info.getConnInterval();
    latency = info.getConnLatency();
    timeout = info.getConnTimeout();
    Serial.printf("[BLE] request=%s actual_interval_us=%u latency=%u supervision_ms=%u\n",
                  idle ? "idle" : "active", unsigned(interval) * 1250u,
                  unsigned(latency), unsigned(timeout) * 10u);
}

void maintainAdvertising(uint32_t now) {
    if (g_advertising.retry(now))
        return;
    g_advertising.checkedAt = now;
    g_advertising.healthy = false;
    auto *advertising = NimBLEDevice::getAdvertising();
    const bool lowPower = g_lowPower.load();
    const bool active = advertising->isAdvertising();
    linkState(active ? Energy::Link::Advertising : Energy::Link::Down);
    if (active && g_advertising.standby == lowPower) {
        g_advertising.healthy = true;
        return;
    }

    if (active && !advertising->stop()) {
        Serial.println("[BLE] Advertising stop failed; retrying");
        return;
    }
    // Keep initial fast discovery and a 1 s upper bound in standby.
    advertising->setMinInterval(lowPower ? 1200 : 160);
    advertising->setMaxInterval(lowPower ? 1600 : 320);
    if (BleServer::connected())
        return;
    linkState(Energy::Link::Down);
    if (advertising->start()) {
        linkState(Energy::Link::Advertising);
        g_advertising.standby = lowPower;
        g_advertising.healthy = true;
        Serial.printf("[BLE] Advertising active: mode=%s\n", lowPower ? "standby" : "active");
    } else {
        Serial.println("[BLE] Advertising start failed; retrying");
    }
}

void queueErrorAckLocked(uint16_t msgId, const char *reason) {
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("status");
    w.String("error");
    w.Key("msgId");
    w.Uint(msgId);
    w.Key("reason");
    w.String(reason);
    w.EndObject();
    g_pendingAck.json = sb.GetString();
    g_pendingAck.ready = true;
}

// Publish before unlocking. Only the first producer wakes loopTask; the same
// poll services link changes, rejected writes and admitted messages together.
void publishLocked(RadioPolicy::Inbox::Kind kind) {
    const bool wake = g_work.post(kind);
    xSemaphoreGive(g_mutex);
    if (wake) LoopWake::notify();
}

std::string buildOkAck(uint16_t msgId, size_t len, uint32_t crc32, uint16_t chunks,
                       const char *msgType) {
    char crcHex[9];
    snprintf(crcHex, sizeof(crcHex), "%08lx", static_cast<unsigned long>(crc32));

    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("status");
    w.String("ok");
    w.Key("msgId");
    w.Uint(msgId);
    w.Key("len");
    w.Uint(static_cast<unsigned>(len));
    w.Key("crc32");
    w.String(crcHex);
    w.Key("chunks");
    w.Uint(chunks);
    if (msgType && msgType[0]) {
        w.Key("type");
        w.String(msgType);
    }
    w.EndObject();
    return std::string(sb.GetString());
}

std::string buildErrAck(uint16_t msgId, const char *reason) {
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("status");
    w.String("error");
    w.Key("msgId");
    w.Uint(msgId);
    w.Key("reason");
    w.String(reason);
    w.EndObject();
    return std::string(sb.GetString());
}

void sendAckNotification(const std::string &payload, const uint32_t *completedAt = nullptr) {
    if (!g_ackChar) {
        return;
    }
    g_ackChar->setValue(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    g_ackChar->notify();
    ++g_acks;
    g_ackBytes += payload.size();
    if (completedAt)
        Serial.printf("[BLE] ACK submitted rx_to_notify_ms=%u bytes=%u\n",
                      unsigned(millis() - *completedAt), unsigned(payload.size()));
    else
        Serial.printf("[BLE] error ACK submitted bytes=%u\n", unsigned(payload.size()));
}

// NimBLE's templated setValue(const T&) uses sizeof(T) for char arrays, so a
// string literal or char buffer would publish its NUL terminator (and for
// char[128], the whole buffer). JSON characteristics must publish strlen().
void setJsonValue(NimBLECharacteristic *characteristic, const char *json) {
    if (!characteristic || !json) {
        return;
    }
    characteristic->setValue(reinterpret_cast<const uint8_t *>(json),
                             static_cast<size_t>(strlen(json)));
}

class PocServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *pServer, ble_gap_conn_desc *desc) override {
        ++g_generation;
        g_connHandle = desc->conn_handle;
        const auto now = millis();
        g_lastBulkMs = now; // security and first sync always use the fast profile
        g_lastActivityMs = now;
        g_connLowPower = false;
        g_lowPower = false;
        NimBLEDevice::setPower(ESP_PWR_LVL_P9);
        // Request low-latency parameters while the link is active.
        pServer->updateConnParams(desc->conn_handle, 6, 12, 0, 200);
        // A bonded peer is encrypted on reconnect; a first-time peer needs the
        // security procedure before any GATT write is accepted.
        if (!desc->sec_state.encrypted) {
            const int rc = NimBLEDevice::startSecurity(desc->conn_handle);
            Serial.printf("[BLE] Requested link security: handle=%u rc=%d\n",
                          desc->conn_handle, rc);
        }
        if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            g_rx.reset();
            g_completed.ready = false;
            g_completed.payload.reset();
            g_pendingAck.ready = false;
            g_connEvent.changed = true;
            g_connEvent.connected = true;
            g_connEvent.connHandle = desc->conn_handle;
            g_connEvent.mtu = pServer->getPeerMTU(desc->conn_handle);
            g_connEvent.peerAddr = NimBLEAddress(desc->peer_ota_addr).toString();
            publishLocked(RadioPolicy::Inbox::Link);
        } else {
            LoopWake::notify(); // Link state still changed outside the mailbox.
        }
    }

    void onDisconnect(NimBLEServer *, ble_gap_conn_desc *desc) override {
        ++g_generation;
        g_connHandle = 0xffff;
        g_connLowPower = false;
        if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            g_rx.reset();
            g_completed.ready = false;
            g_completed.payload.reset();
            g_pendingAck.ready = false;
            g_connEvent.changed = true;
            g_connEvent.connected = false;
            g_connEvent.connHandle = desc->conn_handle;
            g_connEvent.peerAddr = NimBLEAddress(desc->peer_ota_addr).toString();
            publishLocked(RadioPolicy::Inbox::Link);
        } else {
            LoopWake::notify(); // Link state still changed outside the mailbox.
        }
    }

    void onMTUChange(uint16_t MTU, ble_gap_conn_desc *desc) override {
        Serial.printf("[BLE] MTU updated: conn=%u mtu=%u\n", desc->conn_handle, MTU);
    }

    void onAuthenticationComplete(ble_gap_conn_desc *desc) override {
        const bool encrypted = desc->sec_state.encrypted == 1;
        const bool bonded = desc->sec_state.bonded == 1;
        const bool authenticated = desc->sec_state.authenticated == 1;
        Serial.printf(
            "[BLE] Authentication complete: handle=%u encrypted=%d bonded=%d authenticated=%d key=%u\n",
            desc->conn_handle, encrypted, bonded, authenticated,
            static_cast<unsigned>(desc->sec_state.key_size));
        if (!encrypted) {
            // GATT flags alone reject the writes. Queue the termination on the
            // app-side poll so the GAP callback does not re-enter the host stack.
            Serial.printf("[BLE] Dropping unencrypted peer: handle=%u\n", desc->conn_handle);
            if (g_mutex && xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                g_connEvent.dropHandle = desc->conn_handle;
                publishLocked(RadioPolicy::Inbox::Link);
            } else {
                LoopWake::notify();
            }
        }
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *pCharacteristic) override {
        const auto received = millis();
        const auto raw = pCharacteristic->getValue();
        const auto *bytes = raw.data();
        const size_t len = raw.size();
        g_rxChunks.fetch_add(1, std::memory_order_relaxed);
        g_rxBytes.fetch_add(len, std::memory_order_relaxed);

        BlePoc::ChunkHeader hdr{};
        if (!BlePoc::decodeHeader(bytes, len, hdr)) {
            Serial.printf("[BLE] Invalid chunk header (len=%u)\n", static_cast<unsigned>(len));
            if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                g_rx.reset();
                queueErrorAckLocked(0, "bad_header");
                publishLocked(RadioPolicy::Inbox::Delivery);
            }
            return;
        }

        // Re-enter fast GAP for a multi-fragment transfer or clustered writes.
        // Do not renegotiate a quiet Windows link for a lone status sample.
        if (RadioPolicy::bulk(hdr.chunkTotal, received, g_lastActivityMs.load()))
            g_lastBulkMs = received;
        g_lastActivityMs = received;
        const uint8_t *chunkPayload = bytes + BlePoc::kHeaderBytes;
        const size_t chunkLen = len - BlePoc::kHeaderBytes;

        if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
            return;
        }

        if (hdr.chunkIdx == 0) {
            g_rx.reset();
            g_rx.active = true;
            g_rx.msgId = hdr.msgId;
            g_rx.nextChunk = 0;
            g_rx.chunkTotal = hdr.chunkTotal;
            g_rx.totalLen = hdr.totalLen;
            g_rx.expectedCrc32 = hdr.crc32;
            g_rx.buffer.reset(static_cast<char *>(heap_caps_malloc(
                hdr.totalLen + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
            if (!g_rx.buffer) {
                g_rx.reset();
                queueErrorAckLocked(hdr.msgId, "receiver_busy_or_invalid");
                publishLocked(RadioPolicy::Inbox::Delivery);
                return;
            }
        }

        if (!g_rx.active || hdr.msgId != g_rx.msgId || hdr.chunkTotal != g_rx.chunkTotal ||
            hdr.totalLen != g_rx.totalLen || hdr.crc32 != g_rx.expectedCrc32) {
            Serial.printf("[BLE] Metadata mismatch on msg=%u chunk=%u/%u\n", hdr.msgId,
                          hdr.chunkIdx, hdr.chunkTotal);
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "meta_mismatch");
            publishLocked(RadioPolicy::Inbox::Delivery);
            return;
        }

        if (hdr.chunkIdx != g_rx.nextChunk) {
            Serial.printf("[BLE] Out-of-order chunk: expected=%u got=%u\n", g_rx.nextChunk,
                          hdr.chunkIdx);
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "seq_error");
            publishLocked(RadioPolicy::Inbox::Delivery);
            return;
        }

        if (g_rx.used + chunkLen > g_rx.totalLen) {
            Serial.printf("[BLE] Length overflow: buffered=%u chunk=%u total=%u\n",
                          static_cast<unsigned>(g_rx.used),
                          static_cast<unsigned>(chunkLen), static_cast<unsigned>(g_rx.totalLen));
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "len_overflow");
            publishLocked(RadioPolicy::Inbox::Delivery);
            return;
        }

        memcpy(g_rx.buffer.get() + g_rx.used, chunkPayload, chunkLen);
        g_rx.used += chunkLen;
        g_rx.nextChunk++;

        if (g_rx.nextChunk == g_rx.chunkTotal) {
            if (g_rx.used != g_rx.totalLen) {
                Serial.printf("[BLE] Final length mismatch: got=%u expected=%u\n",
                              static_cast<unsigned>(g_rx.used),
                              static_cast<unsigned>(g_rx.totalLen));
                g_rx.reset();
                queueErrorAckLocked(hdr.msgId, "len_mismatch");
            } else if (g_completed.ready) {
                g_rx.reset();
                queueErrorAckLocked(hdr.msgId, "busy");
            } else {
                g_completed.msgId = g_rx.msgId;
                g_completed.chunkTotal = g_rx.chunkTotal;
                g_completed.expectedCrc32 = g_rx.expectedCrc32;
                g_completed.length = g_rx.used;
                g_rx.buffer.get()[g_rx.used] = 0;
                g_completed.payload.swap(g_rx.buffer);
                g_completed.completedAt = millis();
                g_completed.generation = g_generation.load();
                g_completed.ready = true;
                g_rx.reset();
            }
        }

        if (g_completed.ready || g_pendingAck.ready) {
            publishLocked(RadioPolicy::Inbox::Delivery);
        } else {
            xSemaphoreGive(g_mutex);
            // First fragment needs a fast GAP lease even without a delivery.
            if (hdr.chunkIdx == 0) LoopWake::notify();
        }
    }
};

PocServerCallbacks g_serverCallbacks;
RxCallbacks g_rxCallbacks;

void processMessage(CompletedMessage &msg) {
    const uint32_t actualCrc =
        mz_crc32(0, reinterpret_cast<const mz_uint8 *>(msg.payload.get()), static_cast<unsigned>(msg.length));
    if (actualCrc != msg.expectedCrc32) {
        Serial.printf("[BLE] CRC32 mismatch msg=%u expected=0x%08lx actual=0x%08lx\n",
                      msg.msgId, static_cast<unsigned long>(msg.expectedCrc32),
                      static_cast<unsigned long>(actualCrc));
        sendAckNotification(buildErrAck(msg.msgId, "crc_mismatch"));
        return;
    }

    try {
        if (msg.generation != g_generation.load()) return;
        Sync::BlePacket packet;
        packet.generation = msg.generation;
        if (!packet.parse(std::move(msg.payload), msg.length)) {
            sendAckNotification(buildErrAck(msg.msgId, "json_parse_error"));
            return;
        }
        const auto &d = *packet.doc;
        if (!d.HasMember("type") || !d["type"].IsString() || d["type"].GetStringLength() > 64) {
            sendAckNotification(buildErrAck(msg.msgId, "receiver_busy_or_invalid"));
            return;
        }
        // Preserve the original transport identity before unwrapping. Success
        // still means delivered to the existing queue, not merely CRC-valid.
        const auto ack = buildOkAck(msg.msgId, msg.length, actualCrc, msg.chunkTotal, d["type"].GetString());
        if (g_delivery && g_delivery(packet))
            sendAckNotification(ack, &msg.completedAt);
        else
            sendAckNotification(buildErrAck(msg.msgId, "receiver_busy_or_invalid"));
    } catch (const std::bad_alloc &) {
        sendAckNotification(buildErrAck(msg.msgId, "receiver_busy_or_invalid"));
    }
}

} // namespace

void BleServer::begin(Delivery delivery) {
    g_delivery = delivery;

    // USB CDC is optional, including battery wake. Never gate advertising on a host.
    Serial.println("\n[BLE] Nivea Ink BLE Starting...");
    g_mutex = xSemaphoreCreateMutex();

    NimBLEDevice::init(BlePoc::kDeviceName);
    NimBLEDevice::setMTU(517);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
    g_lowPower = false;
    g_connLowPower = false;
    g_advertising = {};

    // LE Secure Connections with bonding and Just Works confirmation. The H716
    // has no keyboard, so MITM (passkey / numeric comparison) cannot be used
    // without adding a pairing UI; the link is still encrypted and the bond
    // survives restarts. The Bridge performs the matching Windows pairing.
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(ESP_IO_CAP_NONE);
    NimBLEDevice::setSecurityInitKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
    NimBLEDevice::setSecurityRespKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);

    g_server = NimBLEDevice::createServer();
    g_server->setCallbacks(&g_serverCallbacks);
    // The application loop also repairs failed starts and updates intervals.
    // Give it sole ownership of application advertising starts.
    g_server->advertiseOnDisconnect(false);

    NimBLEService *service = g_server->createService(BlePoc::kServiceUuid);

    // Require an encrypted link for every application payload. Notifications
    // themselves are protected by the encrypted connection; the read value
    // remains available to a bonded Bridge as the full-ACK fallback.
    g_rxChar = service->createCharacteristic(
        BlePoc::kRxCharUuid,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC);
    g_rxChar->setCallbacks(&g_rxCallbacks);

    g_ackChar = service->createCharacteristic(
        BlePoc::kAckCharUuid,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::NOTIFY);
    setJsonValue(g_ackChar, "{\"status\":\"ready\"}");

    g_requestChar = service->createCharacteristic(
        BlePoc::kRequestCharUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC);
    // Existing readers pick only first/day/offset. The encrypted characteristic
    // also advertises the optional Android adapter without adding GATT handles.
    setJsonValue(g_requestChar, "{\"mobile\":1}");
    service->start();

    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    advertising->addServiceUUID(BlePoc::kServiceUuid);
    advertising->setScanResponse(true);
    const uint32_t now = millis();
    g_advertising.checkedAt = now - RadioPolicy::Advertising::RetryMs;
    maintainAdvertising(now);

    Serial.printf("[BLE] Service configured. Name=%s Address=%s Service=%s bonds=%d\n",
                  BlePoc::kDeviceName, NimBLEDevice::getAddress().toString().c_str(),
                  BlePoc::kServiceUuid, NimBLEDevice::getNumBonds());
}

uint32_t BleServer::nextWaitMs(uint32_t now) {
    return ready() && !connected()
        ? g_advertising.wait(now, g_lowPower.load()) : UINT32_MAX;
}

void BleServer::pollBeforeWave() {
    // A final chunk may have arrived while drawing/planning. One extra
    // opportunity to ACK *admitted* data, never a drain loop or early ACK.
    if (g_work.delivery()) poll();
}

void BleServer::poll() {
    if (!g_mutex || !ready()) return;
    const auto now = millis();
    const bool wasConnected = Energy::counts().link.state == Energy::Link::Connected;
    if (connected()) {
        if (!wasConnected) linkState(Energy::Link::Connected);
        g_advertising.healthy = false;
    } else {
        if (wasConnected) linkState(Energy::Link::Down);
        maintainAdvertising(now);
    }
    if (!g_work.any()) {
        observeLink(now, false);
        return;
    }
    ConnectionEvent connEvt{};
    PendingAck errAck{};
    CompletedMessage completed{};
    int dropHandle = -1;

    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        g_work.taken();
        if (g_connEvent.changed) {
            connEvt = std::move(g_connEvent);
            g_connEvent.changed = false;
        }
        if (g_connEvent.dropHandle >= 0) {
            dropHandle = g_connEvent.dropHandle;
            g_connEvent.dropHandle = -1;
        }
        if (g_pendingAck.ready) {
            errAck = std::move(g_pendingAck);
            g_pendingAck.ready = false;
            g_pendingAck.json.clear();
        }
        if (g_completed.ready) {
            completed.ready = true;
            completed.length = g_completed.length;
            completed.completedAt = g_completed.completedAt;
            completed.generation = g_completed.generation;
            completed.msgId = g_completed.msgId;
            completed.chunkTotal = g_completed.chunkTotal;
            completed.expectedCrc32 = g_completed.expectedCrc32;
            completed.payload.swap(g_completed.payload);
            g_completed.ready = false;
        }
        xSemaphoreGive(g_mutex);
    } else {
        // A callback may have been preempted while holding a pending ACK.
        LoopWake::notify();
    }

    if (connEvt.changed) {
        if (connEvt.connected) {
            Serial.printf("[BLE] Client connected: handle=%u addr=%s mtu=%u\n",
                          connEvt.connHandle, connEvt.peerAddr.c_str(), connEvt.mtu);
        } else {
            Serial.printf("[BLE] Client disconnected: handle=%u addr=%s\n",
                          connEvt.connHandle, connEvt.peerAddr.c_str());
        }
    }

    if (dropHandle >= 0 && g_server) {
        Serial.printf("[BLE] Disconnecting unencrypted link: handle=%d\n", dropHandle);
        g_server->disconnect(static_cast<uint16_t>(dropHandle));
    }

    if (errAck.ready) {
        sendAckNotification(errAck.json);
    }

    if (completed.ready) {
        processMessage(completed);
    }
    observeLink(millis(), connEvt.changed);

}

uint32_t BleServer::generation() { return g_generation.load(); }
void BleServer::setRequest(int first, int day, int offset) {
    if (!g_requestChar) return;
    char out[128];
    snprintf(out, sizeof out, "{\"first\":%d,\"day\":%d,\"offset\":%d,\"mobile\":1}", first, day, offset);
    setJsonValue(g_requestChar, out);
}

void BleServer::reportTraffic() {
    auto &radio = Energy::counts().link;
    linkState(radio.state);
    Serial.printf("[ENERGY] adv_ms=%llu link_ms=%llu adv_starts=%u links=%u rx_chunks=%u rx_B=%u ack=%u ack_B=%u\n",
                  radio.advertising, radio.connected, unsigned(radio.starts), unsigned(radio.connects),
                  unsigned(g_rxChunks.load()), unsigned(g_rxBytes.load()), unsigned(g_acks), unsigned(g_ackBytes));
}

void BleServer::stopForSleep() {
    if (!g_server) return;
    NimBLEDevice::getAdvertising()->stop();
    // The host stop disconnects peers. Preserve the bond store.
    NimBLEDevice::deinit(false);
}

bool BleServer::connected() { return g_server && g_server->getConnectedCount() > 0; }
bool BleServer::ready() { return g_server && g_rxChar && g_ackChar && g_requestChar; }

uint32_t BleServer::lastActivityMs() { return g_lastActivityMs; }
uint32_t BleServer::lastBulkMs() { return g_lastBulkMs; }

void BleServer::setLowPower(bool lowPower) {
    if (!g_server)
        return;

    g_lowPower = lowPower;
    NimBLEDevice::setPower(lowPower ? ESP_PWR_LVL_P3 : ESP_PWR_LVL_P9);

    const auto handle = g_connHandle.load();
    if (connected()) {
        if (handle != 0xffff && g_connLowPower != lowPower) {
            // Connection interval units are 1.25 ms. Idle latency lets the
            // controller skip several empty connection events while retaining
            // the encrypted connection and immediate GATT wake-up.
            g_server->updateConnParams(handle,
                                       lowPower ? 80 : 6,
                                       lowPower ? 160 : 12,
                                       lowPower ? 4 : 0,
                                       lowPower ? 600 : 200);
            g_connLowPower = lowPower;
        }
    }
}
