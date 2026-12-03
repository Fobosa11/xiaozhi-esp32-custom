#include "radio_player.h"

#include <memory>

#include <esp_http_client.h>
#include <esp_log.h>

#include "audio_service.h"
#include "application.h"
#include "demuxer/ogg_demuxer.h"

#define TAG "RadioPlayer"

namespace {
constexpr int kReadChunk = 2048;
constexpr int kReadTimeoutMs = 1500;
}  // namespace

RadioPlayer& RadioPlayer::GetInstance() {
    static RadioPlayer instance;
    return instance;
}

bool RadioPlayer::Play(const std::string& url) {
    // Make sure the previous worker has exited before starting a new one.
    Stop(true);

    // Cut any TTS that is still playing so the radio does not mix with it.
    Application::GetInstance().GetAudioService().ResetDecoder();

    url_ = url;
    stop_.store(false);
    playing_.store(true);

    if (xTaskCreate(TaskEntry, "radio", 6144, this, 5, &task_) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create radio task");
        task_ = nullptr;
        playing_.store(false);
        return false;
    }
    ESP_LOGI(TAG, "Playing radio stream: %s", url_.c_str());
    return true;
}

void RadioPlayer::Stop(bool wait) {
    if (task_ == nullptr) {
        playing_.store(false);
        return;
    }
    stop_.store(true);
    if (wait) {
        for (int i = 0; i < 50 && task_ != nullptr; i++) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    playing_.store(false);
}

void RadioPlayer::TaskEntry(void* arg) {
    static_cast<RadioPlayer*>(arg)->TaskLoop();
    vTaskDelete(nullptr);
}

void RadioPlayer::TaskLoop() {
    esp_http_client_config_t config = {};
    config.url = url_.c_str();
    config.timeout_ms = kReadTimeoutMs;
    config.buffer_size = 4096;
    config.buffer_size_tx = 512;
    config.disable_auto_redirect = false;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        ESP_LOGE(TAG, "Failed to init HTTP client");
        playing_.store(false);
        task_ = nullptr;
        return;
    }
    esp_http_client_set_header(client, "User-Agent", "xiaozhi-radio/1.0");

    if (esp_http_client_open(client, 0) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open stream: %s", url_.c_str());
        esp_http_client_cleanup(client);
        playing_.store(false);
        task_ = nullptr;
        return;
    }
    esp_http_client_fetch_headers(client);

    // OggDemuxer keeps an 8 KB packet buffer, so it must live on the heap: on the
    // task stack it would overflow the task stack and reboot the device.
    auto demuxer = std::make_unique<OggDemuxer>();
    demuxer->OnDemuxerFinished([](const uint8_t* data, int sample_rate, size_t len) {
        auto packet = std::make_unique<AudioStreamPacket>();
        packet->sample_rate = sample_rate > 0 ? sample_rate : 48000;
        packet->frame_duration = 60;
        packet->payload.assign(data, data + len);
        if (!Application::GetInstance().GetAudioService().PushPacketToDecodeQueue(std::move(packet), false)) {
            // Queue is full: give the decoder a moment to catch up.
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    });

    std::unique_ptr<uint8_t[]> buffer(new uint8_t[kReadChunk]);
    while (!stop_.load()) {
        int read = esp_http_client_read(client, reinterpret_cast<char*>(buffer.get()), kReadChunk);
        if (read <= 0) {
            ESP_LOGW(TAG, "Stream ended or read timeout (%d)", read);
            break;
        }
        size_t offset = 0;
        while (offset < static_cast<size_t>(read) && !stop_.load()) {
            size_t used = demuxer->Process(buffer.get() + offset, static_cast<size_t>(read) - offset);
            if (used == 0) {
                break;
            }
            offset += used;
        }
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    playing_.store(false);
    task_ = nullptr;
    ESP_LOGI(TAG, "Radio stream stopped");
}





