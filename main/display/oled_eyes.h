#ifndef OLED_EYES_H
#define OLED_EYES_H

#include <lvgl.h>

/**
 * Animated "eyes" for the 128x64 SSD1306 OLED (xiaozhi-esp32).
 *
 * Two eyes are drawn as rounded squares (the same look as the open-eye frame).
 * Each eye lives inside a clipping box whose height is the visible part of the
 * eye, aligned to the eye's bottom edge. Lowering the lid therefore produces
 * exactly the flat-top / round-bottom shape of the half-closed reference frame,
 * and the same code is reused for the squinting emotions and for blinking.
 */
class OledEyes {
public:
    struct Config {
        int width;       // widget width in px
        int height;      // widget height in px
        int eye_width;   // full (open) eye width
        int eye_height;  // full (open) eye height
        int gap;         // horizontal space between the eyes
        int radius;      // corner radius of the eye
    };

    OledEyes(lv_obj_t* parent, const Config& config);
    ~OledEyes();

    /// emotion names are the ones sent by the xiaozhi protocol
    void SetEmotion(const char* emotion);
    void SetVisible(bool visible);

    lv_obj_t* root() const { return root_; }

private:
    struct Eye {
        lv_obj_t* clip = nullptr;
        lv_obj_t* shape = nullptr;
    };

    static void BlinkExec(void* var, int32_t value);
    static void LidExec(void* var, int32_t value);
    static void BlinkTimerCb(lv_timer_t* timer);

    void ApplyBaseLids();
    void SetBlinkProgress(int32_t progress);
    void StartBlink();

    Config config_;
    Eye eyes_[2];
    lv_obj_t* root_ = nullptr;
    lv_timer_t* blink_timer_ = nullptr;
    int base_height_[2] = {0, 0};  // lid height for the current emotion
    int lid_from_[2] = {0, 0};     // lid height when the last emotion change started
    int closed_height_ = 2;
    bool visible_ = true;
};

#endif  // OLED_EYES_H
