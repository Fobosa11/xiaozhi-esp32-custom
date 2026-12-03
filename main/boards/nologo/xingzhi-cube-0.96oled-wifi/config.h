#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_5
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_6
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_16

#define BUILTIN_LED_GPIO        GPIO_NUM_48
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_40
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_39

#define DISPLAY_SDA_PIN GPIO_NUM_41
#define DISPLAY_SCL_PIN GPIO_NUM_42
#define DISPLAY_WIDTH   128
#define DISPLAY_HEIGHT  64
#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y true

// Software gain applied to the digital microphone samples in NoAudioCodec::Read().
// 1.0 = no gain, 2.0 = +6 dB, 3.0 = +9.5 dB. A soft-knee limiter keeps loud speech
// from hard clipping, but the value is still a trade-off between sensitivity and
// the noise floor.
#define MIC_INPUT_GAIN 2.5f

// Internet radio streams served by the HA host as OGG/Opus (ffmpeg transcoder).
// The xiaozhi server calls the self.audio.play_radio MCP tool, which maps the
// station name to one of these URLs.
#define RADIO_URL_NASHE  "http://192.168.0.52:8088/nashe.ogg"
#define RADIO_URL_RUSROCK "http://192.168.0.52:8089/rock.ogg"

#endif // _BOARD_CONFIG_H_



