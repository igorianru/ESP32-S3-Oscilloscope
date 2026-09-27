#pragma once

#include <Arduino.h>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>

#include "../config/NetworkConfig.h"
#include "../core/OperatingMode.h"
#include "../hardware/AdcCapture.h"
#include "../model/ScopeTypes.h"
#include "../model/LogicAnalyzerTypes.h"
#include "../modes/component/ComponentAnalyzer.h"

namespace scope {

class WebInterface
{
public:
    using ModeChangeCallback = void (*)(void *context, OperatingMode mode);
    using HoldChangeCallback = void (*)(void *context, bool hold);
    using ModeReadCallback = OperatingMode (*)(void *context);
    using HoldReadCallback = bool (*)(void *context);
    using ActionCallback = void (*)(void *context);

    bool begin(
        void *context,
        ModeChangeCallback modeChangeCallback,
        HoldChangeCallback holdChangeCallback,
        ActionCallback actionCallback,
        ModeReadCallback modeReadCallback,
        HoldReadCallback holdReadCallback
    );

    bool isReady() const;
    void publishFrame( const ScopeFrame &frame, const AdcCapture &adc, OperatingMode mode, bool hold);
    void publishState(OperatingMode mode, bool hold);
    void publishComponentResult(const ComponentResult &result);
    void publishLogicAnalyzer(const LogicAnalyzer::Capture &capture);

private:
    struct BroadcastJob
    {
        WebInterface *owner = nullptr;

        size_t length = 0;
        bool inUse = false;
        size_t clientCount = 0;
        int clientFds[network_config::HTTP_MAX_OPEN_SOCKETS] = {};
        char payload[network_config::WEB_SOCKET_PAYLOAD_SIZE] = {};
    };

    static esp_err_t rootHandler(httpd_req_t *request);
    static esp_err_t webSocketHandler(httpd_req_t *request);
    static void broadcastWork(void *argument);

    esp_err_t handleRoot(httpd_req_t *request);
    esp_err_t handleWebSocket(httpd_req_t *request);

    esp_err_t sendCurrentState(httpd_req_t *request);
    esp_err_t sendTextToRequest(httpd_req_t *request, const char *payload);

    BroadcastJob *reserveJob();
    void releaseJob(BroadcastJob &job);
    bool queueJob(BroadcastJob &job);
    void sendJob(BroadcastJob &job);
    void addWebSocketClient(int fd);
    void removeWebSocketClient(int fd);

    bool buildFramePayload(
        BroadcastJob &job,
        const ScopeFrame &frame,
        const AdcCapture &adc,
        OperatingMode mode,
        bool hold
    );

    bool buildStatePayload(
        BroadcastJob &job,
        OperatingMode mode,
        bool hold
    );

    bool buildLogicAnalyzerPayload(
        BroadcastJob &job,
        const LogicAnalyzer::Capture &capture
    );

    static bool appendFormat(
        char *buffer,
        size_t capacity,
        size_t &used,
        const char *format,
        ...
    );

    httpd_handle_t server = nullptr;
    bool ready = false;
    uint32_t lastFrameBroadcastMs = 0;

    void *callbackContext = nullptr;
    ModeChangeCallback onModeChange = nullptr;
    HoldChangeCallback onHoldChange = nullptr;
    ModeReadCallback readMode = nullptr;
    HoldReadCallback readHold = nullptr;
    ActionCallback onAction = nullptr;

    portMUX_TYPE jobMux = portMUX_INITIALIZER_UNLOCKED;
    BroadcastJob jobs[network_config::WEB_BROADCAST_JOB_COUNT];
    portMUX_TYPE clientMux = portMUX_INITIALIZER_UNLOCKED;

    int webSocketClients[network_config::HTTP_MAX_OPEN_SOCKETS] = {};
};

} // namespace scope
