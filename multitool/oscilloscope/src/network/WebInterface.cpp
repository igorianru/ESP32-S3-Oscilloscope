#include "WebInterface.h"

#include <WiFi.h>
#include <stdarg.h>

#include "../config/NetworkCredentials.h"
#include "WebPage.h"

#if !CONFIG_HTTPD_WS_SUPPORT
#error "ESP-IDF HTTP WebSocket support is required"
#endif

namespace scope {

bool WebInterface::begin(
    void *context,
    ModeChangeCallback modeChangeCallback,
    HoldChangeCallback holdChangeCallback,
    ActionCallback actionCallback,
    ModeReadCallback modeReadCallback,
    HoldReadCallback holdReadCallback
)
{
    callbackContext = context;
    onModeChange = modeChangeCallback;
    onHoldChange = holdChangeCallback;
    onAction = actionCallback;
    readMode = modeReadCallback;
    readHold = holdReadCallback;

    for (int i = 0; i < network_config::WEB_BROADCAST_JOB_COUNT; i++) {
        jobs[i].owner = this;
    }

    for (int i = 0; i < network_config::HTTP_MAX_OPEN_SOCKETS; i++) {
        webSocketClients[i] = -1;
    }

    if (strlen(network_credentials::AP_PASSWORD) < 8) {
        Serial.println("WIFI AP ERROR: password must contain at least 8 characters");
        return false;
    }

   WiFi.disconnect(true);

    delay(100);

    if (!WiFi.softAP(
        network_credentials::AP_SSID,
        network_credentials::AP_PASSWORD,
        network_config::AP_CHANNEL,
        0,
        network_config::AP_MAX_CONNECTIONS
    )) {
        Serial.println("WIFI AP START ERROR");
        return false;
    }

    delay(500);

    Serial.printf("WIFI AP SSID: %s\n", WiFi.softAPSSID().c_str());

    Serial.print("WIFI AP IP: ");
    Serial.println(WiFi.softAPIP());
    Serial.print("WIFI AP MAC: ");
    Serial.println(WiFi.softAPmacAddress());

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    config.server_port = network_config::HTTP_PORT;
    config.max_open_sockets = network_config::HTTP_MAX_OPEN_SOCKETS;
    config.max_uri_handlers = network_config::HTTP_MAX_URI_HANDLERS;
    config.stack_size = network_config::HTTP_TASK_STACK;
    config.task_priority = network_config::HTTP_TASK_PRIORITY;
    config.core_id = network_config::HTTP_TASK_CORE;
    config.lru_purge_enable = true;

    const esp_err_t startResult = httpd_start(&server, &config);

    if (startResult != ESP_OK) {
        Serial.printf("HTTP SERVER START ERROR: %s\n", esp_err_to_name(startResult));

        WiFi.softAPdisconnect(true);
        server = nullptr;
        return false;
    }

    httpd_uri_t rootUri = {};
    rootUri.uri = "/";
    rootUri.method = HTTP_GET;
    rootUri.handler = rootHandler;
    rootUri.user_ctx = this;

    httpd_uri_t wsUri = {};
    wsUri.uri = "/ws";
    wsUri.method = HTTP_GET;
    wsUri.handler = webSocketHandler;
    wsUri.user_ctx = this;
    wsUri.is_websocket = true;
    wsUri.handle_ws_control_frames = false;
    wsUri.supported_subprotocol = nullptr;

    esp_err_t registerResult = httpd_register_uri_handler(server, &rootUri);

    if (registerResult == ESP_OK) {
        registerResult = httpd_register_uri_handler(server, &wsUri);
    }

    if (registerResult != ESP_OK) {
        Serial.printf("HTTP ROUTE REGISTER ERROR: %s\n", esp_err_to_name(registerResult));

        httpd_stop(server);
        server = nullptr;
        WiFi.softAPdisconnect(true);
        return false;
    }

    ready = true;

    Serial.println("WIFI WEB UI READY");
    Serial.printf("SSID: %s\n", network_credentials::AP_SSID);
    Serial.printf("PASS: %s\n", network_credentials::AP_PASSWORD);
    Serial.print("URL: http://");
    Serial.println(WiFi.softAPIP());

    Serial.printf(
        "HTTP TASK: core%d, web frame <= %lu ms\n",
        network_config::HTTP_TASK_CORE,
        static_cast<unsigned long>(network_config::WEB_FRAME_INTERVAL_MS)
    );

    return true;
}

bool WebInterface::isReady() const
{
    return ready;
}

void WebInterface::publishFrame(
    const ScopeFrame &frame,
    const AdcCapture &adc,
    OperatingMode mode,
    bool hold
)
{
    if (!ready || server == nullptr) {
        return;
    }

    const uint32_t now = millis();

    if (now - lastFrameBroadcastMs < network_config::WEB_FRAME_INTERVAL_MS) {
        return;
    }

    lastFrameBroadcastMs = now;

    BroadcastJob *job = reserveJob();

    if (job == nullptr) {
        // Если сеть не успела отправить предыдущие кадры, свежий кадр
        // просто пропускаем. ADC и TFT из-за браузера ждать не должны.
        return;
    }

    if (!buildFramePayload(*job, frame, adc,  mode,  hold)) {
        releaseJob(*job);
        return;
    }

    if (!queueJob(*job)) {
        releaseJob(*job);
    }
}

void WebInterface::publishState(
    OperatingMode mode,
    bool hold
)
{
    if (!ready || server == nullptr) {
        return;
    }

    BroadcastJob *job = reserveJob();

    if (job == nullptr) {
        return;
    }

    if (!buildStatePayload(*job, mode, hold)) {
        releaseJob(*job);

        return;
    }

    if (!queueJob(*job)) {
        releaseJob(*job);
    }
}

void WebInterface::publishComponentResult(
    const ComponentResult &result
)
{
    if (!ready || server == nullptr) {
        return;
    }

    BroadcastJob *job = reserveJob();

    if (job == nullptr) {
        return;
    }

    size_t used = 0;

    if (!appendFormat(
        job->payload,
        sizeof(job->payload),
        used,
        "{\"type\":\"component\","
        "\"component\":\"%s\","
        "\"resistance\":%.3f,"
        "\"vfMv\":%lu,"
        "\"anode\":\"%s\","
        "\"cathode\":\"%s\","
        "\"gate\":\"%s\","
        "\"drain\":\"%s\","
        "\"source\":\"%s\","
        "\"channelOnMv\":%lu}",
        ComponentAnalyzer::typeName(result.type),
        result.resistanceOhms,
        result.forwardVoltageMv,
        ComponentAnalyzer::pinName(result.anode),
        ComponentAnalyzer::pinName(result.cathode),
        ComponentAnalyzer::pinName(result.gate),
        ComponentAnalyzer::pinName(result.drain),
        ComponentAnalyzer::pinName(result.source),
        result.channelOnMv
    )) {
        releaseJob(*job);

        return;
    }

    job->length = used;

    if (!queueJob(*job)) {
        releaseJob(*job);
    }
}


void WebInterface::publishLogicAnalyzer(
    const LogicAnalyzer::Capture &capture
)
{
    if (!ready || server == nullptr || !capture.ready) {
        return;
    }

    BroadcastJob *job = reserveJob();

    if (job == nullptr) {
        return;
    }

    if (!buildLogicAnalyzerPayload(*job, capture)) {
        releaseJob(*job);

        return;
    }

    if (!queueJob(*job)) {
        releaseJob(*job);
    }
}

esp_err_t WebInterface::rootHandler(httpd_req_t *request)
{
    auto *web = static_cast<WebInterface *>(request->user_ctx);

    if (web == nullptr) {
        return ESP_FAIL;
    }

    return web->handleRoot(request);
}

esp_err_t WebInterface::webSocketHandler(httpd_req_t *request)
{
    auto *web = static_cast<WebInterface *>(request->user_ctx);

    if (web == nullptr) {
        return ESP_FAIL;
    }

    return web->handleWebSocket(request);
}

void WebInterface::broadcastWork(void *argument)
{
    auto *job = static_cast<BroadcastJob *>(argument);

    if (job == nullptr || job->owner == nullptr) {
        return;
    }

    job->owner->sendJob(*job);
}

esp_err_t WebInterface::handleRoot(httpd_req_t *request)
{
    Serial.printf("HTTP ROOT BEGIN core=%d heap=%u\n", xPortGetCoreID(), ESP.getFreeHeap());
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");

    const esp_err_t result = httpd_resp_send(request, web_page::INDEX_HTML, HTTPD_RESP_USE_STRLEN);

    Serial.printf("HTTP ROOT END result=%s heap=%u\n", esp_err_to_name(result), ESP.getFreeHeap());

    return result;
}

esp_err_t WebInterface::handleWebSocket(httpd_req_t *request)
{
    // Первый вызов обработчика — HTTP Upgrade handshake.
    if (request->method == HTTP_GET) {
        const int fd = httpd_req_to_sockfd(request);
        addWebSocketClient(fd);
        Serial.printf("WEB SOCKET CONNECT: fd=%d\n", fd);

        return ESP_OK;
    }

    httpd_ws_frame_t frame = {};
    frame.type = HTTPD_WS_TYPE_TEXT;

    esp_err_t result = httpd_ws_recv_frame(request, &frame, 0);

    if (result != ESP_OK) {
        return result;
    }

    if (frame.type != HTTPD_WS_TYPE_TEXT) {
        return ESP_OK;
    }

    char command[96] = {};

    if (frame.len >= sizeof(command)) {
        Serial.printf("WEB COMMAND TOO LONG: %u\n", static_cast<unsigned>(frame.len));

        return ESP_FAIL;
    }

    frame.payload = reinterpret_cast<uint8_t *>(command);
    result = httpd_ws_recv_frame(request, &frame, frame.len);

    if (result != ESP_OK) {
        return result;
    }

    command[frame.len] = '\0';

    if (strcmp(command, "GET_STATE") == 0) {
        return sendCurrentState(request);
    }

    if (strcmp(command, "ACTION") == 0) {
        if (onAction != nullptr) {
            onAction(callbackContext);
        }

        return ESP_OK;
    }

    constexpr char MODE_PREFIX[] = "MODE:";

    if (strncmp(command, MODE_PREFIX, sizeof(MODE_PREFIX) - 1) == 0) {
        OperatingMode mode;

        if (operatingModeFromWebId(command + sizeof(MODE_PREFIX) - 1, mode)) {
            if (onModeChange != nullptr) {
                onModeChange(callbackContext, mode);
            }

            return sendCurrentState(request);
        }
    }

    constexpr char HOLD_PREFIX[] = "HOLD:";

    if (strncmp(command, HOLD_PREFIX, sizeof(HOLD_PREFIX) - 1) == 0) {
        const char *value = command + sizeof(HOLD_PREFIX) - 1;

        if ((strcmp(value, "0") == 0 || strcmp(value, "1") == 0) && onHoldChange != nullptr) {
            onHoldChange(callbackContext,strcmp(value, "1") == 0);

            return sendCurrentState(request);
        }
    }

    return ESP_OK;
}

esp_err_t WebInterface::sendCurrentState(httpd_req_t *request)
{
    const OperatingMode mode = readMode != nullptr ? readMode(callbackContext) : OperatingMode::Oscilloscope;
    const bool hold = readHold != nullptr ? readHold(callbackContext) : false;
    char payload[128];

    snprintf(
        payload,
        sizeof(payload),
        "{\"type\":\"state\",\"mode\":\"%s\",\"hold\":%s}",
        operatingModeWebId(mode),
        hold ? "true" : "false"
    );

    return sendTextToRequest(request,payload);
}

esp_err_t WebInterface::sendTextToRequest(httpd_req_t *request,const char *payload)
{
    httpd_ws_frame_t frame = {};
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t *>(const_cast<char *>(payload));
    frame.len = strlen(payload);

    return httpd_ws_send_frame(request, &frame);
}

void WebInterface::addWebSocketClient(int fd)
{
    if (fd < 0) {
        return;
    }

    portENTER_CRITICAL(&clientMux);

    // Уже зарегистрирован.
    for (int i = 0; i < network_config::HTTP_MAX_OPEN_SOCKETS; i++) {
        if (webSocketClients[i] == fd) {
            portEXIT_CRITICAL(&clientMux);

            return;
        }
    }

    // Ищем свободное место.
    for (int i = 0; i < network_config::HTTP_MAX_OPEN_SOCKETS; i++) {
        if (webSocketClients[i] < 0) {
            webSocketClients[i] = fd;

            break;
        }
    }

    portEXIT_CRITICAL(&clientMux);
}

void WebInterface::removeWebSocketClient(int fd)
{
    portENTER_CRITICAL(&clientMux);

    for (int i = 0; i < network_config::HTTP_MAX_OPEN_SOCKETS; i++) {
        if (webSocketClients[i] == fd) {
            webSocketClients[i] = -1;
        }
    }

    portEXIT_CRITICAL(&clientMux);
}

WebInterface::BroadcastJob *WebInterface::reserveJob()
{
    BroadcastJob *job = nullptr;

    portENTER_CRITICAL(&jobMux);

    for (int i = 0; i < network_config::WEB_BROADCAST_JOB_COUNT; i++) {
        if (!jobs[i].inUse) {
            jobs[i].inUse = true;
            jobs[i].length = 0;
            jobs[i].clientCount = 0;
            job = &jobs[i];

            break;
        }
    }

    portEXIT_CRITICAL(&jobMux);

    return job;
}

void WebInterface::releaseJob(BroadcastJob &job)
{
    portENTER_CRITICAL(&jobMux);

    job.length = 0;
    job.clientCount = 0;
    job.inUse = false;

    portEXIT_CRITICAL(&jobMux);
}

bool WebInterface::queueJob(BroadcastJob &job)
{
    if (server == nullptr) {
        return false;
    }

    job.clientCount = 0;

    // Берём снимок списка WebSocket-клиентов.
    // Здесь никаких вызовов HTTP server API нет.
    portENTER_CRITICAL(&clientMux);

    for (int i = 0; i < network_config::HTTP_MAX_OPEN_SOCKETS; i++) {
        const int fd = webSocketClients[i];

        if (fd < 0) {
            continue;
        }

        job.clientFds[job.clientCount] = fd;
        job.clientCount++;

        if (job.clientCount >= network_config::HTTP_MAX_OPEN_SOCKETS) {
            break;
        }
    }

    portEXIT_CRITICAL(&clientMux);

    // Никто не открыл Web UI —
    // нечего отправлять.
    if (job.clientCount == 0) {
        return false;
    }

    return httpd_queue_work(server, broadcastWork, &job) == ESP_OK;
}

void WebInterface::sendJob(BroadcastJob &job)
{
    if (server == nullptr || job.length == 0) {
        releaseJob(job);
        return;
    }

    httpd_ws_frame_t frame = {};

    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t *>(job.payload);
    frame.len = job.length;

    for (size_t i = 0; i < job.clientCount; i++) {
        const int fd = job.clientFds[i];

        const esp_err_t result = httpd_ws_send_frame_async(server, fd, &frame);

        if (result != ESP_OK) {
            Serial.printf("WEB SOCKET SEND ERROR fd=%d: %s\n", fd, esp_err_to_name(result));

            // Клиент отключился —
            // больше ему не отправляем.
            removeWebSocketClient(fd);
        }
    }

    releaseJob(job);
}

bool WebInterface::buildFramePayload(
    BroadcastJob &job,
    const ScopeFrame &frame,
    const AdcCapture &adc,
    OperatingMode mode,
    bool hold
)
{
    size_t used = 0;

    const SignalInfo &info = frame.info;
    const uint32_t minMv = adc.rawToMillivolts(info.minRaw);
    const uint32_t maxMv = adc.rawToMillivolts(info.maxRaw);
    float vpp = 0.0f;

    if (maxMv >= minMv) {
        vpp = (maxMv - minMv) / 1000.0f;
    }

    float periodUs = 0.0f;

    if (frame.sampleRate > 0 && info.periodSamples > 0) {
        periodUs = (info.periodSamples * 1000000.0f) / frame.sampleRate;
    }

    if (!appendFormat(
        job.payload,
        sizeof(job.payload),
        used,
        "{\"type\":\"frame\",\"mode\":\"%s\",\"hold\":%s,"
        "\"sequence\":%lu,\"frequency\":%.3f,\"frequencyReliable\":%s,"
        "\"periodUs\":%.3f,\"vpp\":%.4f,\"sampleRate\":%lu,"
        "\"viewMin\":%d,\"viewMax\":%d,\"points\":[",
        operatingModeWebId(mode),
        hold ? "true" : "false",
        static_cast<unsigned long>(frame.sequence),
        info.frequencyHz,
        info.frequencyReliable ? "true" : "false",
        periodUs,
        vpp,
        static_cast<unsigned long>(frame.sampleRate),
        frame.viewMin,
        frame.viewMax
    )) {
        return false;
    }

    const int visibleSamples = constrain(frame.visibleSamples, 1, config::SAMPLE_COUNT);
    const int pointCount = min(network_config::WEB_GRAPH_POINTS, visibleSamples);

    for (int i = 0; i < pointCount; i++) {
        int index = frame.startSample;

        if (pointCount > 1) {
            index += static_cast<int>((static_cast<int64_t>(i) * (visibleSamples - 1)) / (pointCount - 1));
        }

        index = constrain(index, 0, config::SAMPLE_COUNT - 1);

        if (!appendFormat(
            job.payload,
            sizeof(job.payload),
            used,
            i == 0 ? "%u" : ",%u",
            static_cast<unsigned>(frame.processedSamples[index])
        )) {
            return false;
        }
    }

    if (!appendFormat(job.payload, sizeof(job.payload), used, "]}")) {
        return false;
    }

    job.length = used;

    return true;
}


bool WebInterface::buildLogicAnalyzerPayload(
    BroadcastJob &job,
    const LogicAnalyzer::Capture &capture
)
{
    if (
        capture.sampleCount == 0 ||
        capture.sampleCount > LogicAnalyzer::MAX_SAMPLES ||
        capture.channelCount == 0 ||
        capture.channelCount > LogicAnalyzer::CHANNEL_COUNT
    ) {
        return false;
    }

    size_t used = 0;

    constexpr size_t METADATA_RESERVE = 384;
    constexpr uint32_t MAX_WEB_LOGIC_POINTS = 4096;

    const size_t payloadCapacity = sizeof(job.payload);
    const size_t availableForHex =
        payloadCapacity > METADATA_RESERVE ? payloadCapacity - METADATA_RESERVE : 0;

    uint32_t pointCount = static_cast<uint32_t>(availableForHex / 2);

    if (pointCount > MAX_WEB_LOGIC_POINTS) {
        pointCount = MAX_WEB_LOGIC_POINTS;
    }

    if (pointCount > capture.sampleCount) {
        pointCount = capture.sampleCount;
    }

    if (pointCount < 2) {
        return false;
    }

    if (!appendFormat(
        job.payload,
        sizeof(job.payload),
        used,
        "{\"type\":\"logic\",\"sampleRate\":%lu,\"sampleCount\":%lu,"
        "\"channelCount\":%u,\"triggerChannel\":%u,\"triggerFalling\":%s,"
        "\"triggerIndex\":%lu,\"pointCount\":%lu,\"data\":\"",
        static_cast<unsigned long>(capture.sampleRate),
        static_cast<unsigned long>(capture.sampleCount),
        capture.channelCount,
        capture.triggerChannel,
        capture.triggerFalling ? "true" : "false",
        static_cast<unsigned long>(capture.triggerIndex),
        static_cast<unsigned long>(pointCount)
    )) {
        return false;
    }

    static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";

    for (uint32_t i = 0; i < pointCount; i++) {
        uint32_t sampleIndex = 0;

        if (pointCount > 1) {
            sampleIndex = static_cast<uint32_t>(
                (static_cast<uint64_t>(i) * (capture.sampleCount - 1)) /
                (pointCount - 1)
            );
        }

        const uint8_t value = capture.samples[sampleIndex];

        if (used + 2 >= sizeof(job.payload)) {
            return false;
        }

        job.payload[used++] = HEX_DIGITS[value >> 4];
        job.payload[used++] = HEX_DIGITS[value & 0x0F];
    }

    if (!appendFormat(job.payload, sizeof(job.payload), used, "\"}")) {
        return false;
    }

    job.length = used;

    return true;
}

bool WebInterface::buildStatePayload(BroadcastJob &job, OperatingMode mode, bool hold)
{
    const int written = snprintf(
        job.payload,
        sizeof(job.payload),
        "{\"type\":\"state\",\"mode\":\"%s\",\"hold\":%s}",
        operatingModeWebId(mode),
        hold ? "true" : "false"
    );

    if (written <= 0 || static_cast<size_t>(written) >= sizeof(job.payload)) {
        return false;
    }

    job.length = static_cast<size_t>(written);

    return true;
}

bool WebInterface::appendFormat(char *buffer, size_t capacity, size_t &used, const char *format, ...)
{
    if (buffer == nullptr || format == nullptr || used >= capacity) {
        return false;
    }

    va_list arguments;
    va_start(arguments, format);

    const int written = vsnprintf(buffer + used, capacity - used, format, arguments);

    va_end(arguments);

    if (written < 0 || static_cast<size_t>(written) >= capacity - used) {
        return false;
    }

    used += static_cast<size_t>(written);
    return true;
}

} // namespace scope
