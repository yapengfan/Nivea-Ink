#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp32s3/rom/miniz.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ble_protocol.h"

namespace {

NimBLEServer *g_server = nullptr;
NimBLECharacteristic *g_rxChar = nullptr;
NimBLECharacteristic *g_ackChar = nullptr;

SemaphoreHandle_t g_mutex = nullptr;

struct ReassemblyState {
    bool active = false;
    uint16_t msgId = 0;
    uint16_t nextChunk = 0;
    uint16_t chunkTotal = 0;
    uint32_t totalLen = 0;
    uint32_t expectedCrc32 = 0;
    std::vector<uint8_t> buffer;

    void reset() {
        active = false;
        msgId = 0;
        nextChunk = 0;
        chunkTotal = 0;
        totalLen = 0;
        expectedCrc32 = 0;
        buffer.clear();
    }
};

struct CompletedMessage {
    bool ready = false;
    uint16_t msgId = 0;
    uint16_t chunkTotal = 0;
    uint32_t expectedCrc32 = 0;
    std::vector<uint8_t> payload;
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
};

ReassemblyState g_rx;
CompletedMessage g_completed;
PendingAck g_pendingAck;
ConnectionEvent g_connEvent;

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

void sendAckNotification(const std::string &payload) {
    if (!g_ackChar) {
        return;
    }
    g_ackChar->setValue(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    g_ackChar->notify();
    Serial.printf("[BLE-POC] ACK sent (%u bytes): %s\n", static_cast<unsigned>(payload.size()),
                  payload.c_str());
}

class PocServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *pServer, ble_gap_conn_desc *desc) override {
        // Request lower connection interval for snappy chunk transfers.
        pServer->updateConnParams(desc->conn_handle, 6, 12, 0, 200);
        if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            g_rx.reset();
            g_completed.ready = false;
            g_completed.payload.clear();
            g_pendingAck.ready = false;
            g_connEvent.changed = true;
            g_connEvent.connected = true;
            g_connEvent.connHandle = desc->conn_handle;
            g_connEvent.mtu = pServer->getPeerMTU(desc->conn_handle);
            g_connEvent.peerAddr = NimBLEAddress(desc->peer_ota_addr).toString();
            xSemaphoreGive(g_mutex);
        }
    }

    void onDisconnect(NimBLEServer *pServer, ble_gap_conn_desc *desc) override {
        if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            g_rx.reset();
            g_completed.ready = false;
            g_completed.payload.clear();
            g_pendingAck.ready = false;
            g_connEvent.changed = true;
            g_connEvent.connected = false;
            g_connEvent.connHandle = desc->conn_handle;
            g_connEvent.peerAddr = NimBLEAddress(desc->peer_ota_addr).toString();
            xSemaphoreGive(g_mutex);
        }
        NimBLEDevice::startAdvertising();
    }

    void onMTUChange(uint16_t MTU, ble_gap_conn_desc *desc) override {
        Serial.printf("[BLE-POC] MTU updated: conn=%u mtu=%u\n", desc->conn_handle, MTU);
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *pCharacteristic) override {
        std::string raw = pCharacteristic->getValue();
        const auto *bytes = reinterpret_cast<const uint8_t *>(raw.data());
        const size_t len = raw.size();

        BlePoc::ChunkHeader hdr{};
        if (!BlePoc::decodeHeader(bytes, len, hdr)) {
            Serial.printf("[BLE-POC] Invalid chunk header (len=%u)\n", static_cast<unsigned>(len));
            if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                g_rx.reset();
                queueErrorAckLocked(0, "bad_header");
                xSemaphoreGive(g_mutex);
            }
            return;
        }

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
            g_rx.buffer.reserve(hdr.totalLen);
        }

        if (!g_rx.active || hdr.msgId != g_rx.msgId || hdr.chunkTotal != g_rx.chunkTotal ||
            hdr.totalLen != g_rx.totalLen || hdr.crc32 != g_rx.expectedCrc32) {
            Serial.printf("[BLE-POC] Metadata mismatch on msg=%u chunk=%u/%u\n", hdr.msgId,
                          hdr.chunkIdx, hdr.chunkTotal);
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "meta_mismatch");
            xSemaphoreGive(g_mutex);
            return;
        }

        if (hdr.chunkIdx != g_rx.nextChunk) {
            Serial.printf("[BLE-POC] Out-of-order chunk: expected=%u got=%u\n", g_rx.nextChunk,
                          hdr.chunkIdx);
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "seq_error");
            xSemaphoreGive(g_mutex);
            return;
        }

        if (g_rx.buffer.size() + chunkLen > g_rx.totalLen) {
            Serial.printf("[BLE-POC] Length overflow: buffered=%u chunk=%u total=%u\n",
                          static_cast<unsigned>(g_rx.buffer.size()),
                          static_cast<unsigned>(chunkLen), static_cast<unsigned>(g_rx.totalLen));
            g_rx.reset();
            queueErrorAckLocked(hdr.msgId, "len_overflow");
            xSemaphoreGive(g_mutex);
            return;
        }

        g_rx.buffer.insert(g_rx.buffer.end(), chunkPayload, chunkPayload + chunkLen);
        g_rx.nextChunk++;

        Serial.printf("[BLE-POC] Chunk msg=%u [%u/%u] +%u bytes (%u/%u)\n", hdr.msgId,
                      hdr.chunkIdx + 1, hdr.chunkTotal, static_cast<unsigned>(chunkLen),
                      static_cast<unsigned>(g_rx.buffer.size()),
                      static_cast<unsigned>(g_rx.totalLen));

        if (g_rx.nextChunk == g_rx.chunkTotal) {
            if (g_rx.buffer.size() != g_rx.totalLen) {
                Serial.printf("[BLE-POC] Final length mismatch: got=%u expected=%u\n",
                              static_cast<unsigned>(g_rx.buffer.size()),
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
                g_completed.payload.swap(g_rx.buffer);
                g_completed.ready = true;
                g_rx.reset();
            }
        }

        xSemaphoreGive(g_mutex);
    }
};

PocServerCallbacks g_serverCallbacks;
RxCallbacks g_rxCallbacks;

void processMessage(const CompletedMessage &msg) {
    const uint32_t actualCrc =
        mz_crc32(0, msg.payload.data(), static_cast<unsigned>(msg.payload.size()));
    if (actualCrc != msg.expectedCrc32) {
        Serial.printf("[BLE-POC] CRC32 mismatch msg=%u expected=0x%08lx actual=0x%08lx\n",
                      msg.msgId, static_cast<unsigned long>(msg.expectedCrc32),
                      static_cast<unsigned long>(actualCrc));
        sendAckNotification(buildErrAck(msg.msgId, "crc_mismatch"));
        return;
    }

    // Null-terminated copy for RapidJSON parsing and Serial printing.
    std::string jsonStr(reinterpret_cast<const char *>(msg.payload.data()), msg.payload.size());

    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonStr.c_str(), jsonStr.size());
    if (doc.HasParseError() || !doc.IsObject()) {
        Serial.printf("[BLE-POC] JSON parse failed msg=%u err=%d offset=%u\n", msg.msgId,
                      static_cast<int>(doc.GetParseError()),
                      static_cast<unsigned>(doc.GetErrorOffset()));
        sendAckNotification(buildErrAck(msg.msgId, "json_parse_error"));
        return;
    }

    const char *msgType = nullptr;
    if (doc.HasMember("type") && doc["type"].IsString()) {
        msgType = doc["type"].GetString();
    }

    Serial.println("============================================================");
    Serial.printf("[BLE-POC] RX OK msgId=%u chunks=%u bytes=%u crc32=0x%08lx type=%s\n",
                  msg.msgId, msg.chunkTotal, static_cast<unsigned>(jsonStr.size()),
                  static_cast<unsigned long>(actualCrc), msgType ? msgType : "<none>");
    Serial.println("[BLE-POC] JSON Payload:");
    Serial.println(jsonStr.c_str());
    Serial.println("============================================================");

    sendAckNotification(buildOkAck(msg.msgId, jsonStr.size(), actualCrc, msg.chunkTotal, msgType));
}

} // namespace

void setup() {
    Serial.begin(115200);
    // Give USB-CDC a brief window to enumerate so early boot logs are visible.
    const uint32_t waitStart = millis();
    while (!Serial && millis() - waitStart < 2000) {
        delay(10);
    }

    Serial.println("\n[BLE-POC] Nivea Ink H716 BLE Prototype Starting...");
    g_mutex = xSemaphoreCreateMutex();

    NimBLEDevice::init(BlePoc::kDeviceName);
    NimBLEDevice::setMTU(517);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);

    g_server = NimBLEDevice::createServer();
    g_server->setCallbacks(&g_serverCallbacks);
    g_server->advertiseOnDisconnect(true);

    NimBLEService *service = g_server->createService(BlePoc::kServiceUuid);

    g_rxChar = service->createCharacteristic(
        BlePoc::kRxCharUuid, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    g_rxChar->setCallbacks(&g_rxCallbacks);

    g_ackChar = service->createCharacteristic(
        BlePoc::kAckCharUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    g_ackChar->setValue("{\"status\":\"ready\"}");

    service->start();

    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    advertising->addServiceUUID(BlePoc::kServiceUuid);
    advertising->setScanResponse(true);
    advertising->start();

    Serial.printf("[BLE-POC] Advertising started. Name=%s Address=%s Service=%s\n",
                  BlePoc::kDeviceName, NimBLEDevice::getAddress().toString().c_str(),
                  BlePoc::kServiceUuid);
}

void loop() {
    ConnectionEvent connEvt{};
    PendingAck errAck{};
    CompletedMessage completed{};

    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (g_connEvent.changed) {
            connEvt = g_connEvent;
            g_connEvent.changed = false;
        }
        if (g_pendingAck.ready) {
            errAck = std::move(g_pendingAck);
            g_pendingAck.ready = false;
            g_pendingAck.json.clear();
        }
        if (g_completed.ready) {
            completed.ready = true;
            completed.msgId = g_completed.msgId;
            completed.chunkTotal = g_completed.chunkTotal;
            completed.expectedCrc32 = g_completed.expectedCrc32;
            completed.payload.swap(g_completed.payload);
            g_completed.ready = false;
        }
        xSemaphoreGive(g_mutex);
    }

    if (connEvt.changed) {
        if (connEvt.connected) {
            Serial.printf("[BLE-POC] Client connected: handle=%u addr=%s mtu=%u\n",
                          connEvt.connHandle, connEvt.peerAddr.c_str(), connEvt.mtu);
        } else {
            Serial.printf("[BLE-POC] Client disconnected: handle=%u addr=%s (re-advertising)\n",
                          connEvt.connHandle, connEvt.peerAddr.c_str());
        }
    }

    if (errAck.ready) {
        sendAckNotification(errAck.json);
    }

    if (completed.ready) {
        processMessage(completed);
    }

    delay(5);
}
