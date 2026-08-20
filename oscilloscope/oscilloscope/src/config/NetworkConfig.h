#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

namespace scope {
namespace network_config {

constexpr uint8_t AP_CHANNEL = 6;
constexpr uint8_t AP_MAX_CONNECTIONS = 2;

constexpr uint16_t HTTP_PORT = 80;
constexpr uint16_t HTTP_MAX_OPEN_SOCKETS = 7;
constexpr uint16_t HTTP_MAX_URI_HANDLERS = 4;
constexpr uint32_t HTTP_TASK_STACK = 6144;
constexpr UBaseType_t HTTP_TASK_PRIORITY = 3;
constexpr BaseType_t HTTP_TASK_CORE = 0;

// В браузер не отправляем все 4096 отсчётов. Для экрана этого достаточно,
// а сетевой трафик и сериализация остаются небольшими.
constexpr int WEB_GRAPH_POINTS = 320;
constexpr uint32_t WEB_FRAME_INTERVAL_MS = 100; // До 10 кадров/с в браузере.
constexpr size_t WEB_SOCKET_PAYLOAD_SIZE = 4096;
constexpr int WEB_BROADCAST_JOB_COUNT = 2;

} // namespace network_config
} // namespace scope
