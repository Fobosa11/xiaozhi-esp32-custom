#include "oled_eyes.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>

namespace {

constexpr int kLidOpenProgress = 256;  // 0 = closed, 256 = fully open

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

int LidHeightForFactor(int eye_height, int closed_height, float factor) {
    int height = static_cast<int>(eye_height * factor + 0.5f);
    return std::max(closed_height, std::min(eye_height, height));
}

}  // namespace

OledEyes::OledEyes(lv_obj_t* parent, const Config& config) : config_(config) {
    closed_height_ = std::max(2, config_.eye_height / 12);

    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, config_.width, config_.height);
    lv_obj_set_style_bg_opa(root_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

    // Both eyes sit on the same baseline, like in the reference frames: the
    // lid moves downwards while the bottom edge of the eye stays in place.
    const int dx = config_.gap / 2 + config_.eye_width / 2;
    const int baseline = -(config_.height - config_.eye_height) / 2;

    for (int i = 0; i < 2; i++) {
        Eye& eye = eyes_[i];

        eye.clip = lv_obj_create(root_);
        lv_obj_remove_style_all(eye.clip);
        lv_obj_set_size(eye.clip, config_.eye_width, config_.eye_height);
        lv_obj_set_style_bg_opa(eye.clip, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(eye.clip, 0, 0);
        lv_obj_clear_flag(eye.clip, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(eye.clip, LV_ALIGN_BOTTOM_MID, i == 0 ? -dx : dx, baseline);

        eye.shape = lv_obj_create(eye.clip);
        lv_obj_remove_style_all(eye.shape);
        lv_obj_set_size(eye.shape, config_.eye_width, config_.eye_height);
        // The OLED is driven through a monochrome converter where LVGL's black
        // ends up as a lit pixel, so the eye must be drawn black to look white
        // on the panel (same as the text and the status icons).
        lv_obj_set_style_bg_opa(eye.shape, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(eye.shape, lv_color_black(), 0);
        lv_obj_set_style_radius(eye.shape, config_.radius, 0);
        lv_obj_align(eye.shape, LV_ALIGN_BOTTOM_MID, 0, 0);

        base_height_[i] = config_.eye_height;
        lid_from_[i] = config_.eye_height;
    }

    blink_timer_ = lv_timer_create(BlinkTimerCb, lv_rand(2500, 6000), this);
}

OledEyes::~OledEyes() {
    if (blink_timer_ != nullptr) {
        lv_timer_delete(blink_timer_);
        blink_timer_ = nullptr;
    }
    lv_anim_delete(this, BlinkExec);
    lv_anim_delete(this, LidExec);
    if (root_ != nullptr) {
        lv_obj_delete(root_);
        root_ = nullptr;
    }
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

    if (IsAny(emotion, {"happy", "laughing", "funny", "delicious", "kissy", "loving",
                        "confident", "relaxed"})) {
        left = right = 0.40f;
    } else if (IsAny(emotion, {"sad", "crying", "embarrassed"})) {
        left = right = 0.55f;
    } else if (IsAny(emotion, {"angry"})) {
        left = right = 0.30f;
    } else if (IsAny(emotion, {"sleepy"})) {
        left = right = 0.0f;  // eyes shut
    } else if (IsAny(emotion, {"surprised", "shocked"})) {
        left = right = 1.0f;
    } else if (IsAny(emotion, {"thinking", "confused", "winking"})) {
        left = 1.0f;
        right = 0.40f;
    } else if (IsAny(emotion, {"silly"})) {
        left = right = 0.70f;
    } else if (IsAny(emotion, {"cool"})) {
        left = right = 0.45f;
    }

    int target[2];
    target[0] = (left == 0.0f)
        ? closed_height_ : LidHeightForFactor(config_.eye_height, closed_height_, left);
    target[1] = (right == 0.0f)
        ? closed_height_ : LidHeightForFactor(config_.eye_height, closed_height_, right);

    lv_anim_delete(this, BlinkExec);
    lv_anim_delete(this, LidExec);
    for (int i = 0; i < 2; i++) {
        lid_from_[i] = (eyes_[i].clip != nullptr) ? lv_obj_get_height(eyes_[i].clip)
                                                   : base_height_[i];
        base_height_[i] = target[i];
    }

    if (lid_from_[0] == base_height_[0] && lid_from_[1] == base_height_[1]) {
        ApplyBaseLids();
        return;
    }

    // Ease into the new expression instead of snapping, so the eyes feel alive.
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, this);
    lv_anim_set_exec_cb(&anim, LidExec);
    lv_anim_set_values(&anim, 0, kLidOpenProgress);
    lv_anim_set_duration(&anim, 140);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void OledEyes::ApplyBaseLids() {
    for (int i = 0; i < 2; i++) {
        if (eyes_[i].clip != nullptr) {
            lv_obj_set_height(eyes_[i].clip, base_height_[i]);
        }
    }
}

void OledEyes::LidExec(void* var, int32_t progress) {
    auto self = static_cast<OledEyes*>(var);
    progress = std::max<int32_t>(0, std::min<int32_t>(kLidOpenProgress, progress));
    for (int i = 0; i < 2; i++) {
        if (self->eyes_[i].clip == nullptr) {
            continue;
        }
        int height = self->lid_from_[i] +
            (self->base_height_[i] - self->lid_from_[i]) * progress / kLidOpenProgress;
        lv_obj_set_height(self->eyes_[i].clip, height);
    }
}

void OledEyes::SetBlinkProgress(int32_t progress) {
    progress = std::max<int32_t>(0, std::min<int32_t>(kLidOpenProgress, progress));
    for (int i = 0; i < 2; i++) {
        if (eyes_[i].clip == nullptr) {
            continue;
        }
        int height = closed_height_ +
            (base_height_[i] - closed_height_) * progress / kLidOpenProgress;
        lv_obj_set_height(eyes_[i].clip, height);
    }
}

void OledEyes::StartBlink() {
    // A blink restarts from the current expression, so finish any pending lid
    // transition first and then animate a full close/open cycle.
    lv_anim_delete(this, LidExec);
    ApplyBaseLids();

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
    static_cast<OledEyes*>(var)->SetBlinkProgress(value);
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
    if (self->base_height_[0] <= self->closed_height_ + 1 &&
        self->base_height_[1] <= self->closed_height_ + 1) {
        return;  // already shut (sleepy), nothing to blink
    }
    self->StartBlink();
}
