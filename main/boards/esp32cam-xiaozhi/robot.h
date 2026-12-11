#pragma once

// Gerak robot (2 servo 360) dan joget.
#include "application.h"
#include "assets/lang_config.h"
#include "audio/audio_service.h"
#include "audio/demuxer/ogg_demuxer.h"
#include "config.h"

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace robot {

static const char* kTag = "Robot";
static std::mutex servo_mutex;
static esp_timer_handle_t stop_timer = nullptr;
static int64_t stop_at_us = 0;
static std::atomic<bool> dancing{false};
static std::atomic<bool> stop_dance{false};
static void (*dance_light)(bool) = nullptr;

// arah: 1 = roda maju, -1 = roda mundur, 0 = diam (tanpa sinyal, servo tidak merayap)
static void SetServo(ledc_channel_t channel, int direction, bool reversed) {
    uint32_t duty = 0;
    if (direction != 0) {
        int sign = reversed ? -direction : direction;
        int pulse_us = 1500 + sign * SERVO_SPEED_US;
        duty = pulse_us * 16384 / 20000;   // periode 20 ms, resolusi 14 bit
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, channel);
}

static void SetWheels(int left, int right) {
    SetServo(LEDC_CHANNEL_2, left, SERVO_LEFT_REVERSED);
    SetServo(LEDC_CHANNEL_3, right, SERVO_RIGHT_REVERSED);
}

static void InitServo(gpio_num_t pin, ledc_channel_t channel) {
    gpio_reset_pin(pin);   // lepaskan TX/RX dari fungsi serial
    ledc_channel_config_t config = {};
    config.gpio_num = pin;
    config.speed_mode = LEDC_LOW_SPEED_MODE;
    config.channel = channel;
    config.timer_sel = LEDC_TIMER_2;
    config.duty = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&config));
}

// light dipanggil saat lagu joget mulai (true) dan selesai (false)
inline void Init(void (*light)(bool)) {
    dance_light = light;

    // Timer 0 dipakai kamera, timer 1 dipakai LED
    ledc_timer_config_t timer_config = {};
    timer_config.speed_mode = LEDC_LOW_SPEED_MODE;
    timer_config.duty_resolution = LEDC_TIMER_14_BIT;
    timer_config.timer_num = LEDC_TIMER_2;
    timer_config.freq_hz = 50;
    timer_config.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer_config));
    InitServo(SERVO_LEFT_GPIO, LEDC_CHANNEL_2);
    InitServo(SERVO_RIGHT_GPIO, LEDC_CHANNEL_3);

    esp_timer_create_args_t args = {};
    args.callback = [](void*) {
        std::lock_guard<std::mutex> lock(servo_mutex);
        // Abaikan kalau sudah ada perintah gerak yang lebih baru
        if (esp_timer_get_time() >= stop_at_us - 5000) {
            SetWheels(0, 0);
        }
    };
    args.name = "robot_stop";
    ESP_ERROR_CHECK(esp_timer_create(&args, &stop_timer));
}

// Bergerak sebentar lalu berhenti sendiri. false = perintah tidak dikenal / sedang joget.
inline bool Move(const std::string& direction) {
    int left = 0, right = 0, ms = 0;
    if (direction == "maju") {
        left = 1, right = 1, ms = MOVE_STRAIGHT_MS;
    } else if (direction == "mundur") {
        left = -1, right = -1, ms = MOVE_STRAIGHT_MS;
    } else if (direction == "kiri") {
        left = -1, right = 1, ms = MOVE_TURN_MS;
    } else if (direction == "kanan") {
        left = 1, right = -1, ms = MOVE_TURN_MS;
    } else {
        return false;
    }
    if (dancing) {
        return false;
    }
    std::lock_guard<std::mutex> lock(servo_mutex);
    esp_timer_stop(stop_timer);   // aman walau timer tidak berjalan
    SetWheels(left, right);
    stop_at_us = esp_timer_get_time() + ms * 1000LL;
    esp_timer_start_once(stop_timer, ms * 1000ULL);
    return true;
}

// Pola joget, diulang sampai lagu habis
struct Step {
    int left;
    int right;
    int ms;
};

static const Step kSteps[] = {
    {-1, 1, 300}, {0, 0, 150},   // putar kiri
    {1, -1, 300}, {0, 0, 150},   // putar kanan
    {-1, 1, 300}, {0, 0, 150},   // putar kiri
    {1, -1, 300}, {0, 0, 150},   // putar kanan
    {1, 1, 300},  {0, 0, 150},   // maju
    {-1, -1, 300}, {0, 0, 150},  // mundur
};

// Atur roda sesuai waktu sejak lagu mulai
static void DanceStep(int64_t start_us) {
    int total = 0;
    for (const Step& step : kSteps) {
        total += step.ms;
    }
    int now = static_cast<int>((esp_timer_get_time() - start_us) / 1000) % total;
    for (const Step& step : kSteps) {
        if (now < step.ms) {
            std::lock_guard<std::mutex> lock(servo_mutex);
            if (!stop_dance) {
                SetWheels(step.left, step.right);
            }
            return;
        }
        now -= step.ms;
    }
}

// Tunggu jawaban suara selesai, lalu tutup obrolan supaya mic tidak mengirim musik
static void EndChat() {
    auto& app = Application::GetInstance();
    auto& audio = app.GetAudioService();
    bool spoke = false;
    for (int i = 0; i < 120 && !stop_dance; i++) {   // paling lama 12 detik
        DeviceState state = app.GetDeviceState();
        if (state == kDeviceStateIdle) {
            return;
        }
        if (state == kDeviceStateSpeaking) {
            spoke = true;
        } else if ((spoke && audio.IsPlaybackIdle()) || (!spoke && i >= 25)) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    for (int i = 0; i < 5 && !stop_dance; i++) {
        DeviceState state = app.GetDeviceState();
        if (state != kDeviceStateListening && state != kDeviceStateSpeaking) {
            break;
        }
        app.ToggleChatState();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

static void PlayAndMove() {
    auto& audio = Application::GetInstance().GetAudioService();
    const std::string_view& song = Lang::Sounds::OGG_JOGET;
    const int64_t start_us = esp_timer_get_time();

    auto demuxer = std::make_unique<OggDemuxer>();
    demuxer->OnPacket([&audio, start_us](const uint8_t* data, int sample_rate,
                                         int frame_duration_ms, size_t size) {
        if (stop_dance) {
            return;
        }
        DanceStep(start_us);
        auto packet = std::make_unique<AudioStreamPacket>();
        packet->sample_rate = sample_rate;
        packet->frame_duration = frame_duration_ms;
        packet->payload.assign(data, data + size);
        audio.PushPacketToDecodeQueue(std::move(packet), true);   // menunggu antrean kosong
    });
    demuxer->Process(reinterpret_cast<const uint8_t*>(song.data()), song.size());

    // Tunggu sisa lagu selesai diputar
    while (!stop_dance && !audio.IsPlaybackIdle()) {
        DanceStep(start_us);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void DanceTask(void*) {
    vTaskDelay(pdMS_TO_TICKS(300));   // beri waktu hasil perintah terkirim
    EndChat();
    if (!stop_dance) {
        ESP_LOGI(kTag, "Joget mulai");
        dance_light(true);
        PlayAndMove();
        dance_light(false);
    }
    {
        std::lock_guard<std::mutex> lock(servo_mutex);
        SetWheels(0, 0);
    }
    if (stop_dance) {
        Application::GetInstance().GetAudioService().ResetDecoder();
    }
    ESP_LOGI(kTag, "Joget selesai");
    dancing = false;
    vTaskDelete(nullptr);
}

inline void Dance() {
    bool expected = false;
    if (!dancing.compare_exchange_strong(expected, true)) {
        return;
    }
    stop_dance = false;
    if (xTaskCreate(DanceTask, "dance", 6144, nullptr, 3, nullptr) != pdPASS) {
        ESP_LOGE(kTag, "Task joget gagal dibuat");
        dancing = false;
    }
}

// Dipanggil tombol. true = tombol sudah dipakai untuk menghentikan joget.
inline bool StopDance() {
    if (!dancing) {
        return false;
    }
    stop_dance = true;
    {
        std::lock_guard<std::mutex> lock(servo_mutex);
        SetWheels(0, 0);
    }
    Application::GetInstance().GetAudioService().ResetDecoder();
    return true;
}

}  // namespace robot
