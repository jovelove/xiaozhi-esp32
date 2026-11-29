#pragma once

#include <cstring>
#include <memory>
#include <mutex>

#include "cJSON.h"
#include "config.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nvs.h"
#include "servo_calibration_page.h"

namespace {

struct ServoAngles {
    uint8_t center, on, off;
    bool valid() const {
        return on <= 180 && off <= 180 &&
               ((on < center && center < off) || (off < center && center < on));
    }
};
struct ServoMove {
    uint8_t target, center;
};

ServoAngles saved_angles{SERVO_LAMP_CENTER_DEGREES, SERVO_LAMP_ON_DEGREES, SERVO_LAMP_OFF_DEGREES};
std::mutex angles_mutex;
QueueHandle_t servo_moves = nullptr;

void LoadServoAngles() {
    nvs_handle_t handle;
    if (nvs_open("servo_lamp", NVS_READONLY, &handle) == ESP_OK) {
        ServoAngles angles{};
        size_t size = sizeof(angles);
        if (nvs_get_blob(handle, "angles_v1", &angles, &size) == ESP_OK && size == sizeof(angles) &&
            angles.valid()) {
            saved_angles = angles;
        }
        nvs_close(handle);
    }
}

esp_err_t StoreServoAngles(const ServoAngles& angles) {
    nvs_handle_t handle;
    auto err = nvs_open("servo_lamp", NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, "angles_v1", &angles, sizeof(angles));
        if (err == ESP_OK)
            err = nvs_commit(handle);
        nvs_close(handle);
    }
    return err;
}

void QueueServoMove(uint8_t target, uint8_t center) {
    ServoMove move{target, center};
    xQueueOverwrite(servo_moves, &move);
}

void QueueLampSwitch(bool on) {
    std::lock_guard lock(angles_mutex);
    QueueServoMove(on ? saved_angles.on : saved_angles.off, saved_angles.center);
}

esp_err_t GetAngles(httpd_req_t* req) {
    char json[64];
    {
        std::lock_guard lock(angles_mutex);
        snprintf(json, sizeof(json), R"({"center":%d,"on":%d,"off":%d})", saved_angles.center,
                 saved_angles.on, saved_angles.off);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

bool ReadAngle(const cJSON* root, const char* key, uint8_t& angle) {
    auto item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(item) || item->valueint != item->valuedouble || item->valueint < 0 ||
        item->valueint > 180)
        return false;
    angle = item->valueint;
    return true;
}

esp_err_t ChangeAngles(httpd_req_t* req) {
    char body[192];
    char type[32];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
        strcmp(type, "application/json") != 0 || !req->content_len ||
        req->content_len >= sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "请求格式无效");
    }
    size_t used = 0;
    while (used < req->content_len) {
        int bytes = httpd_req_recv(req, body + used, req->content_len - used);
        if (bytes <= 0)
            return ESP_FAIL;
        used += bytes;
    }
    body[used] = 0;
    const char* end = nullptr;
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_ParseWithOpts(body, &end, true),
                                                         cJSON_Delete);
    ServoAngles angles{};
    if (!root || end != body + used || !ReadAngle(root.get(), "center", angles.center) ||
        !ReadAngle(root.get(), "on", angles.on) || !ReadAngle(root.get(), "off", angles.off)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "请填写三个 0–180 的整数角度");
    }
    if (!angles.valid()) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "中位须严格位于开灯和关灯角度之间");
    }
    auto action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root.get(), "action"));
    if (!action)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少动作");
    bool save = strcmp(action, "save") == 0;
    uint8_t target = angles.center;
    if (strcmp(action, "on") == 0)
        target = angles.on;
    else if (strcmp(action, "off") == 0)
        target = angles.off;
    else if (!save && strcmp(action, "center") != 0)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "未知动作");

    if (save && StoreServoAngles(angles) != ESP_OK)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "保存失败，请重试");
    {
        std::lock_guard lock(angles_mutex);
        if (save)
            saved_angles = angles;
        QueueServoMove(target, angles.center);
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, save ? "已保存并应用" : "已接受试动指令");
}

bool StartServoCalibration() {
    static httpd_handle_t server = nullptr;
    if (!servo_moves)
        return false;
    if (server)
        return true;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 8080;
    config.ctrl_port = 32769;
    config.max_open_sockets = 2;
    config.lru_purge_enable = true;
    if (ESP_ERROR_CHECK_WITHOUT_ABORT(httpd_start(&server, &config)) != ESP_OK)
        return false;
    const httpd_uri_t routes[] = {
        {.uri = "/",
         .method = HTTP_GET,
         .handler =
             [](httpd_req_t* req) {
                 httpd_resp_set_type(req, "text/html; charset=utf-8");
                 return httpd_resp_sendstr(req, kServoCalibrationPage);
             }},
        {.uri = "/angles", .method = HTTP_GET, .handler = GetAngles},
        {.uri = "/angles", .method = HTTP_POST, .handler = ChangeAngles},
    };
    for (const auto& route : routes) {
        if (ESP_ERROR_CHECK_WITHOUT_ABORT(httpd_register_uri_handler(server, &route)) != ESP_OK) {
            httpd_stop(server);
            server = nullptr;
            return false;
        }
    }
    return true;
}
}  // namespace
