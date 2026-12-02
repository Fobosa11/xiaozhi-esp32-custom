#ifndef OLED_EYES_H
#define OLED_EYES_H

#include <lvgl.h>
#include <cstdint>

/**
 * Animated "eyes" for the 128x64 SSD1306 OLED (xiaozhi-esp32).
 *
 * Two eyes are drawn as rounded squares (the same look as the open-eye frame).
 * Each eye is clipped from the top: only the bottom "lid" pixels are visible,
 * so lowering the lid produces exactly the flat-top / round-bottom shape of the
 * half-closed reference frame. The same code is reused for the squinting
 * emotions and for blinking.
 *
 * The pixels are rasterised into an alpha-only buffer and shown through an
 * lv_image with a black recolor, instead of drawing rounded rectangles through
 * LVGL's rect renderer: on this monochrome panel the rect renderer for radius
 * > 0 overflows the LVGL task stack in LVGL 9.5, while an alpha image is safe.
 *
 * Animations:
 *   - idle blinking (single and double), random saccades (looking around),
 *   - smooth lid transitions for every emotion,
 *   - happy bounces, surprised pop, angry shake, slow sad/sleepy droop,
 *   - "thinking" look up and to the side.
 */
class OledEyes {
public:
    struct Config {
        int width;       // widget (canvas) width in px
        int height;      // widget (canvas) height in px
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
    enum class Delayed { kBlink, kLook, kLookCenter };

    static void BlinkExec(void* var, int32_t value);
    static void LidExec(void* var, int32_t value);
    static void LookExec(void* var, int32_t value);
    static void ShakeExec(void* var, int32_t value);
    static void PopExec(void* var, int32_t value);
    static void BlinkTimerCb(lv_timer_t* timer);
    static void DelayedTimerCb(lv_timer_t* timer);

    void Render();
    void ApplyLids(int lid_left, int lid_right);
    void StartBlink();
    void StartLook(int dx, int dy, int duration_ms);
    void StartShake(int amplitude, int cycles);
    void StartPop(int dy);
    void AnimateLids(int duration_ms);
    void ScheduleDelayed(Delayed action, uint32_t delay_ms);
    void CancelDelayed();

    Config config_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* image_ = nullptr;
    lv_image_dsc_t dsc_ = {};
    uint8_t* pixels_ = nullptr;
    lv_timer_t* blink_timer_ = nullptr;
    lv_timer_t* delayed_timer_ = nullptr;
    Delayed pending_action_ = Delayed::kBlink;

    int base_lid_[2] = {0, 0};  // lid height for the current emotion
    int lid_from_[2] = {0, 0};  // lid height when the last change started
    int cur_lid_[2] = {0, 0};   // lid height currently rendered
    int closed_lid_ = 3;
    int off_x_ = 0;             // current eye offset (saccades / shake / pop)
    int off_y_ = 0;
    int look_from_[2] = {0, 0}; // start offsets of the current look animation
    int look_to_[2] = {0, 0};   // target offsets of the current look animation
    bool visible_ = true;
};

#endif  // OLED_EYES_H
