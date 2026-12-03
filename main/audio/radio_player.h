#ifndef RADIO_PLAYER_H
#define RADIO_PLAYER_H

#include <atomic>
#include <string>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/**
 * Streams an OGG/Opus internet radio station into the regular audio playback
 * pipeline. The stream is demuxed with OggDemuxer and each Opus packet is pushed
 * to AudioService, so decoding, resampling and the speaker path stay unchanged.
 */
class RadioPlayer {
public:
    static RadioPlayer& GetInstance();

    /// Start playing the given OGG/Opus stream. Stops the previous stream first.
    bool Play(const std::string& url);

    /// Stop playback. When wait is true the call blocks until the worker exits.
    void Stop(bool wait = false);

    bool IsPlaying() const { return playing_.load(); }

private:
    RadioPlayer() = default;
    RadioPlayer(const RadioPlayer&) = delete;
    RadioPlayer& operator=(const RadioPlayer&) = delete;

    static void TaskEntry(void* arg);
    void TaskLoop();

    std::atomic<bool> stop_{false};
    std::atomic<bool> playing_{false};
    TaskHandle_t task_ = nullptr;
    std::string url_;
};

#endif  // RADIO_PLAYER_H
