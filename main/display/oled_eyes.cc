#include "oled_eyes.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include <esp_log.h>

#define TAG "OledEyes"

namespace {

constexpr int kLidOpenProgress = 256;  // 0 = closed, 256 = fully open
constexpr float kPi = 3.14159265358979f;

bool IsAny(const char* emotion, std::initializer_list<const char*> names) {
    if (emotion == nullptr) {
        return false;
    }
    for (const char* name : names) {
        if (std::strcmp(emotion, name) == 0) {
            return true;
        }
    }
    return false;
}

int LidForFactor(int eye_height, int closed_lid, float factor) {
    int lid = static_cast<int>(eye_height * factor + 0.5f);
    return std::max(closed_lid, std::min(eye_height, lid));
}

// Pixel-centre test for a rounded rectangle of w x h with corner radius r.
bool InsideRoundedRect(float px, float py, int w, int h, int r) {
    if (px < 0.0f || py < 0.0f || px >= w || py >= h) {
        return false;
    }
    if (r <= 0) {
        return true;
    }
    const float cx = (px < w - px) ? px : (w - px);
    const float cy = (py < h - py) ? py : (h - py);
    if (cx >= r || cy >= r) {
        return true;
    }
    const float dx = r - cx;
    const float dy = r - cy;
    return dx * dx + dy * dy <= static_cast<float>(r) * r;
}

}  // namespace

OledEyes::OledEyes(lv_obj_t* parent, const Config& config) : config_(config) {
    closed_lid_ = std::max(2, config_.eye_height / 12);

    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, config_.width, config_.height);
    lv_obj_set_style_bg_opa(root_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

    pixels_ = static_cast<uint8_t*>(std::calloc(static_cast<size_t>(config_.width) * config_.height, 1));
    if (pixels_ == nullptr) {
        ESP_LOGE(TAG, "no memory for %dx%d eye buffer", config_.width, config_.height);
        return;
    }

    dsc_ = {};
    dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc_.header.cf = LV_COLOR_FORMAT_A8;
    dsc_.header.w = config_.width;
    dsc_.header.h = config_.height;
    dsc_.header.stride = config_.width;
    dsc_.data_size = static_cast<uint32_t>(config_.width) * config_.height;
    dsc_.data = pixels_;

    image_ = lv_image_create(root_);
    lv_image_set_src(image_, &dsc_);
    // The OLED is driven through a monochrome converter where LVGL's black ends
    // up as a lit pixel, so the eyes are tinted black (they look white on the
    // panel, like the text and the status icons). An A8 image needs the recolor
    // to turn the alpha mask into actual pixels.
    lv_obj_set_style_image_recolor(image_, lv_color_black(), 0);
    lv_obj_set_style_image_recolor_opa(image_, LV_OPA_COVER, 0);
    lv_obj_center(image_);

    for (int i = 0; i < 2; i++) {
        base_lid_[i] = config_.eye_height;
        lid_from_[i] = config_.eye_height;
        cur_lid_[i] = config_.eye_height;
    }
    Render();

    blink_timer_ = lv_timer_create(BlinkTimerCb, lv_rand(2500, 6000), this);
}

OledEyes::~OledEyes() {
    CancelDelayed();
    if (blink_timer_ != nullptr) {
        lv_timer_delete(blink_timer_);
        blink_timer_ = nullptr;
    }
    lv_anim_delete(this, BlinkExec);
    lv_anim_delete(this, LidExec);
    lv_anim_delete(this, LookExec);
    lv_anim_delete(this, ShakeExec);
    lv_anim_delete(this, PopExec);
    if (root_ != nullptr) {
        lv_obj_delete(root_);
        root_ = nullptr;
    }
    std::free(pixels_);
    pixels_ = nullptr;
}

void OledEyes::SetVisible(bool visible) {
    visible_ = visible;
    if (root_ == nullptr) {
        return;
    }
    if (visible) {
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    }
}

void OledEyes::SetEmotion(const char* emotion) {
    float left = 1.0f;
    float right = 1.0f;
    int duration_ms = 140;
    int shake_amplitude = 0;
    int pop_offset = 0;
    bool happy_bounce = false;
    bool thinking_look = false;

    if (IsAny(emotion, {"happy", "laughing", "funny", "delicious", "kissy", "loving",
                        "confident", "relaxed"})) {
        left = right = 0.40f;
        happy_bounce = true;
    } else if (IsAny(emotion, {"sad", "crying", "embarrassed"})) {
        left = right = 0.55f;
        duration_ms = 420;  // slow droop
    } else if (IsAny(emotion, {"angry"})) {
        left = right = 0.30f;
        duration_ms = 120;
        shake_amplitude = 2;
    } else if (IsAny(emotion, {"sleepy"})) {
        left = right = 0.0f;  // eyes shut
        duration_ms = 900;    // very slow close
    } else if (IsAny(emotion, {"surprised", "shocked"})) {
        left = right = 1.0f;
        duration_ms = 110;
        pop_offset = -2;
    } else if (IsAny(emotion, {"thinking", "confused", "winking"})) {
        left = 1.0f;
        right = 0.40f;
        thinking_look = true;
    } else if (IsAny(emotion, {"silly"})) {
        left = right = 0.70f;
    } else if (IsAny(emotion, {"cool"})) {
        left = right = 0.45f;
    }

    int target[2];
    target[0] = (left == 0.0f)
        ? closed_lid_ : LidForFactor(config_.eye_height, closed_lid_, left);
    target[1] = (right == 0.0f)
        ? closed_lid_ : LidForFactor(config_.eye_height, closed_lid_, right);

    CancelDelayed();
    lv_anim_delete(this, BlinkExec);
    lv_anim_delete(this, LidExec);
    for (int i = 0; i < 2; i++) {
        lid_from_[i] = cur_lid_[i];
        base_lid_[i] = target[i];
    }

    ESP_LOGI(TAG, "emotion '%s' -> lids %d/%d px", emotion ? emotion : "(null)",
             target[0], target[1]);

    const bool changed = (lid_from_[0] != base_lid_[0]) || (lid_from_[1] != base_lid_[1]);
    if (changed) {
        AnimateLids(duration_ms);
    } else {
        ApplyLids(lid_from_[0], lid_from_[1]);
    }

    if (shake_amplitude != 0) {
        StartShake(shake_amplitude, 3);
    }
    if (pop_offset != 0) {
        StartPop(pop_offset);
    }
    if (thinking_look) {
        ScheduleDelayed(Delayed::kLook, 250);
        ScheduleDelayed(Delayed::kLookCenter, 1200);
    }
    if (happy_bounce) {
        // Two quick bounces after the squint settles.
        ScheduleDelayed(Delayed::kBlink, 320);
    }
}

void OledEyes::ApplyLids(int lid_left, int lid_right) {
    cur_lid_[0] = std::max(closed_lid_, std::min(config_.eye_height, lid_left));
    cur_lid_[1] = std::max(closed_lid_, std::min(config_.eye_height, lid_right));
    Render();
}

void OledEyes::Render() {
    if (pixels_ == nullptr) {
        return;
    }
    std::memset(pixels_, 0, static_cast<size_t>(config_.width) * config_.height);

    const int baseline_offset = (config_.height - config_.eye_height) / 2;
    const int bottom = config_.height - baseline_offset + off_y_;
    const int top = bottom - config_.eye_height;
    const int dx = config_.gap / 2 + config_.eye_width / 2;

    for (int eye = 0; eye < 2; eye++) {
        const int center_x = config_.width / 2 + off_x_ + (eye == 0 ? -dx : dx);
        const int left = center_x - config_.eye_width / 2;
        const int lid = cur_lid_[eye];
        if (lid <= 0) {
            continue;
        }
        for (int y = bottom - lid; y < bottom; y++) {
            if (y < 0 || y >= config_.height) {
                continue;
            }
            for (int x = left; x < left + config_.eye_width; x++) {
                if (x < 0 || x >= config_.width) {
                    continue;
                }
                const int rel_y = y - top;
                const int rel_x = x - left;
                if (InsideRoundedRect(rel_x + 0.5f, rel_y + 0.5f, config_.eye_width,
                                      config_.eye_height, config_.radius)) {
                    pixels_[y * config_.width + x] = 255;
                }
            }
        }
    }
    if (image_ != nullptr) {
        lv_obj_invalidate(image_);
    }
}

void OledEyes::AnimateLids(int duration_ms) {
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, LidExec);
    lv_anim_set_values(&anim, 0, kLidOpenProgress);
    lv_anim_set_duration(&anim, duration_ms);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void OledEyes::LidExec(void* var, int32_t progress) {
    auto self = static_cast<OledEyes*>(var);
    progress = std::max<int32_t>(0, std::min<int32_t>(kLidOpenProgress, progress));
    int lid[2];
    for (int i = 0; i < 2; i++) {
        lid[i] = self->lid_from_[i] +
            (self->base_lid_[i] - self->lid_from_[i]) * progress / kLidOpenProgress;
    }
    self->ApplyLids(lid[0], lid[1]);
}

void OledEyes::StartLook(int dx, int dy, int duration_ms) {
    lv_anim_delete(this, LookExec);
    lv_anim_delete(this, ShakeExec);
    lv_anim_delete(this, PopExec);
    look_from_[0] = off_x_;
    look_from_[1] = off_y_;
    look_to_[0] = dx;
    look_to_[1] = dy;

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, LookExec);
    lv_anim_set_values(&anim, 0, kLidOpenProgress);
    lv_anim_set_duration(&anim, duration_ms);
    lv_anim_set_reverse_duration(&anim, 220);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
    lv_anim_start(&anim);
}

void OledEyes::LookExec(void* var, int32_t progress) {
    auto self = static_cast<OledEyes*>(var);
    const int p = std::max<int32_t>(0, std::min<int32_t>(kLidOpenProgress, progress));
    self->off_x_ = self->look_from_[0] +
        (self->look_to_[0] - self->look_from_[0]) * p / kLidOpenProgress;
    self->off_y_ = self->look_from_[1] +
        (self->look_to_[1] - self->look_from_[1]) * p / kLidOpenProgress;
    self->Render();
}

void OledEyes::StartShake(int amplitude, int cycles) {
    lv_anim_delete(this, LookExec);
    lv_anim_delete(this, ShakeExec);
    lv_anim_delete(this, PopExec);
    const int start_x = off_x_;

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, ShakeExec);
    lv_anim_set_values(&anim, 0, kLidOpenProgress);
    lv_anim_set_duration(&anim, 300);
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);

    // Keep the starting offset in the look slots so ShakeExec is self-contained.
    look_from_[0] = start_x;
    look_to_[0] = amplitude;
    look_to_[1] = cycles;
}

void OledEyes::ShakeExec(void* var, int32_t progress) {
    auto self = static_cast<OledEyes*>(var);
    const float p = static_cast<float>(progress) / kLidOpenProgress;
    const float cycles = static_cast<float>(self->look_to_[1]);
    self->off_x_ = self->look_from_[0] +
        static_cast<int>(std::lround(self->look_to_[0] * std::sin(p * 2.0f * kPi * cycles)));
    self->Render();
}

void OledEyes::StartPop(int dy) {
    lv_anim_delete(this, PopExec);
    lv_anim_delete(this, ShakeExec);
    look_to_[1] = dy;

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, PopExec);
    lv_anim_set_values(&anim, 0, kLidOpenProgress);
    lv_anim_set_duration(&anim, 240);
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void OledEyes::PopExec(void* var, int32_t progress) {
    auto self = static_cast<OledEyes*>(var);
    const float p = static_cast<float>(progress) / kLidOpenProgress;
    self->off_y_ = static_cast<int>(std::lround(self->look_to_[1] * std::sin(p * kPi)));
    self->off_x_ = 0;
    self->Render();
}

void OledEyes::StartBlink() {
    // A blink restarts from the current expression, so finish any pending lid
    // transition first and then animate a full close/open cycle.
    lv_anim_delete(this, LidExec);
    ApplyLids(base_lid_[0], base_lid_[1]);

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, BlinkExec);
    lv_anim_set_values(&anim, kLidOpenProgress, 0);
    lv_anim_set_duration(&anim, 80);
    lv_anim_set_reverse_duration(&anim, 120);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
    lv_anim_start(&anim);
}

void OledEyes::BlinkExec(void* var, int32_t value) {
    auto self = static_cast<OledEyes*>(var);
    const int progress = std::max<int32_t>(0, std::min<int32_t>(kLidOpenProgress, value));
    int lid[2];
    for (int i = 0; i < 2; i++) {
        lid[i] = self->closed_lid_ +
            (self->base_lid_[i] - self->closed_lid_) * progress / kLidOpenProgress;
    }
    self->ApplyLids(lid[0], lid[1]);
}

void OledEyes::ScheduleDelayed(Delayed action, uint32_t delay_ms) {
    CancelDelayed();
    pending_action_ = action;
    delayed_timer_ = lv_timer_create(DelayedTimerCb, delay_ms, this);
    lv_timer_set_repeat_count(delayed_timer_, 1);
}

void OledEyes::CancelDelayed() {
    if (delayed_timer_ != nullptr) {
        lv_timer_delete(delayed_timer_);
        delayed_timer_ = nullptr;
    }
}

void OledEyes::DelayedTimerCb(lv_timer_t* timer) {
    auto self = static_cast<OledEyes*>(lv_timer_get_user_data(timer));
    if (self == nullptr) {
        return;
    }
    const Delayed kind = self->pending_action_;
    // The timer is one-shot and gets deleted by LVGL after this callback.
    self->delayed_timer_ = nullptr;

    switch (kind) {
        case Delayed::kBlink:
            self->StartBlink();
            break;
        case Delayed::kLook:
            self->StartLook(3, -2, 160);
            break;
        case Delayed::kLookCenter:
            self->StartLook(0, 0, 180);
            break;
    }
}

void OledEyes::BlinkTimerCb(lv_timer_t* timer) {
    auto self = static_cast<OledEyes*>(lv_timer_get_user_data(timer));
    if (self == nullptr) {
        return;
    }
    lv_timer_set_period(timer, lv_rand(2500, 6000));

    if (!self->visible_) {
        return;
    }
    if (self->base_lid_[0] <= self->closed_lid_ + 1 &&
        self->base_lid_[1] <= self->closed_lid_ + 1) {
        return;  // already shut (sleepy), nothing to blink
    }

    const int roll = lv_rand(0, 99);
    if (roll < 55) {
        self->StartBlink();
    } else if (roll < 75) {
        // Double blink.
        self->StartBlink();
        self->ScheduleDelayed(Delayed::kBlink, 280);
    } else if (roll < 90) {
        // Look to one side, then return automatically.
        const int dx = (lv_rand(0, 1) != 0) ? 4 : -4;
        const int dy = static_cast<int>(lv_rand(0, 2)) - 1;
        self->StartLook(dx, dy, 180);
    } else {
        // Look up for a moment (as if thinking).
        self->StartLook(0, -2, 200);
    }
}
