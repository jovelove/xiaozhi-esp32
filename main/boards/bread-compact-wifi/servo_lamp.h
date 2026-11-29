#pragma once

#include "config.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mcp_server.h"

namespace {

constexpr auto kServoMode = LEDC_LOW_SPEED_MODE;
constexpr auto kServoChannel = LEDC_CHANNEL_2;
constexpr auto kServoTimer = LEDC_TIMER_2;
constexpr int kServoFrequency = 50;
constexpr auto kServoResolution = LEDC_TIMER_10_BIT;

// Match ESP32Servo::write() and its 10-bit PWM quantization on the reference board.
constexpr uint32_t ServoDuty(uint32_t degrees) {
    const uint32_t pulse_us = 544 + degrees * (2400 - 544) / 180;
    return pulse_us * (1U << kServoResolution) / (1000000 / kServoFrequency);
}

esp_err_t SetServoAngle(uint32_t degrees) {
    const auto duty = ServoDuty(degrees);
    // Only the servo task writes this channel after initialization.
    auto err = ledc_set_duty(kServoMode, kServoChannel, duty);
    if (err == ESP_OK) {
        err = ledc_update_duty(kServoMode, kServoChannel);
    }
    if (err == ESP_OK) {
        ESP_LOGI("ServoLamp", "GPIO14 PWM set to %u degrees (duty %u/1024)",
                 static_cast<unsigned>(degrees), static_cast<unsigned>(duty));
    }
    return err;
}

void ServoLampTask(void*) {
    uint32_t degrees;
    for (;;) {
        if (xTaskNotifyWait(0, UINT32_MAX, &degrees, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (ESP_ERROR_CHECK_WITHOUT_ABORT(SetServoAngle(degrees)) == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        ESP_ERROR_CHECK_WITHOUT_ABORT(SetServoAngle(SERVO_LAMP_CENTER_DEGREES));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
}

void InitializeServoLamp() {
    ledc_timer_config_t timer{};
    timer.speed_mode = kServoMode;
    timer.duty_resolution = kServoResolution;
    timer.timer_num = kServoTimer;
    timer.freq_hz = kServoFrequency;
    timer.clk_cfg = LEDC_AUTO_CLK;
    if (ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_timer_config(&timer)) != ESP_OK) {
        return;
    }

    ledc_channel_config_t channel{};
    channel.gpio_num = SERVO_LAMP_GPIO;
    channel.speed_mode = kServoMode;
    channel.channel = kServoChannel;
    channel.timer_sel = kServoTimer;
    channel.duty = ServoDuty(SERVO_LAMP_CENTER_DEGREES);
    if (ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_channel_config(&channel)) != ESP_OK) {
        return;
    }

    TaskHandle_t task = nullptr;
    if (xTaskCreate(ServoLampTask, "servo_lamp", 3072, nullptr, 3, &task) != pdPASS) {
        ESP_LOGE("ServoLamp", "Could not start servo task");
        return;
    }

    auto& server = McpServer::GetInstance();
    server.AddTool("self.lamp.turn_on", "打开实体灯", PropertyList(),
                   [task](const PropertyList&) -> ReturnValue {
                       xTaskNotify(task, SERVO_LAMP_ON_DEGREES, eSetValueWithOverwrite);
                       return std::string("已接受开灯动作");
                   });
    server.AddTool("self.lamp.turn_off", "关闭实体灯", PropertyList(),
                   [task](const PropertyList&) -> ReturnValue {
                       xTaskNotify(task, SERVO_LAMP_OFF_DEGREES, eSetValueWithOverwrite);
                       return std::string("已接受关灯动作");
                   });
}

}  // namespace
