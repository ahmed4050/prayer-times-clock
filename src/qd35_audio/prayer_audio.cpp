#ifdef PRAYER_PORTRAIT
#include "prayer_audio.h"
#include "es8311.h"
#include "sound_energy.h"
#include "card_player.h"
#include "../lvgl_port.h"
#include <Arduino.h>
#include <Wire.h>
#include <driver/i2s_std.h>
#include <atomic>
#include <math.h>

extern const uint8_t adhan_start[] asm("_binary_data_adhan_pcm_start");
extern const uint8_t adhan_end[] asm("_binary_data_adhan_pcm_end");
static i2s_chan_handle_t tx, rx;
struct AudioCommand { uint8_t type; char path[256]; };
static QueueHandle_t commands;
static std::atomic<bool> file_failed{false};
static std::atomic<bool> playing{false}, stopped{false};
static std::atomic<uint8_t> volume{60};
static bool ready;
static bool microphone_ready;
static std::atomic<uint8_t> sensitivity{60};
static std::atomic<uint32_t> last_sound{0};
static std::atomic<uint32_t> last_mic_read{0};
static std::atomic<uint16_t> microphone_level{0};

static void microphone_task(void *) {
    int16_t samples[320];
    float floor = 0;
    uint32_t frames = 0, playback_guard_frames = 0;
    unsigned loud_frames = 0;
    uint8_t cached_sensitivity = 255;
    float margin = 0;
    for (;;) {
        size_t bytes = 0;
        if (i2s_channel_read(rx, samples, sizeof(samples), &bytes, 500) != ESP_OK || bytes < 8) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        size_t count = bytes / 4;
        const uint32_t now = millis();
        last_mic_read = now;
        int64_t sum[2] = {};
        uint64_t square[2] = {};
        for (size_t i = 0; i < count; ++i) {
            for (int ch = 0; ch < 2; ++ch) {
                int32_t sample = samples[2*i+ch];
                sum[ch] += sample;
                square[ch] += uint32_t(sample * sample);
            }
        }
        // Remove DC offset and accept either mono slot from the ES8311 ADC.
        float level = 0;
        for (int ch = 0; ch < 2; ++ch) {
            uint64_t energy = sound_variance_numerator(sum[ch], square[ch], count);
            level = max(level, sqrtf(float(energy) / float(count * count)));
        }
        microphone_level = min(uint32_t(level), uint32_t(32767));
        if (playing) playback_guard_frames = 50;
        if (playing || playback_guard_frames) {
            if (!playing) --playback_guard_frames;
            loud_frames = 0;
            continue;
        }
        if (frames < 100) {
            floor += (level - floor) / float(++frames);
            if (frames == 100) log_i("MIC_CALIBRATED floor=%u", unsigned(floor));
            continue;
        }
        uint8_t selected_sensitivity = sensitivity.load();
        if (selected_sensitivity != cached_sensitivity) {
            cached_sensitivity = selected_sensitivity;
            margin = 4000.0f * powf(0.01f, selected_sensitivity / 100.0f);
        }
        float threshold = floor + max(margin, floor * 0.5f);
        if (level > threshold) {
            if (++loud_frames >= 3 || level > threshold * 2) last_sound = now;
        } else {
            loud_frames = 0;
            floor += (level - floor) * 0.002f;
        }
        static uint32_t last_log;
        if (now - last_log > 60000) {
            last_log = now;
            log_i("MIC_LEVEL=%u floor=%u threshold=%u", unsigned(level), unsigned(floor), unsigned(threshold));
        }
    }
}

static void audio_task(void *) {
    AudioCommand request;
    int16_t stereo[512];
    for (;;) {
        xQueueReceive(commands, &request, portMAX_DELAY);
        uint8_t command = request.type;
        if (getCpuFrequencyMhz() != 240) {
            lvgl_port_lock(-1);
            setCpuFrequencyMhz(240);
            lvgl_port_unlock();
        }
        const size_t samples = (adhan_end - adhan_start) / 2;
        const bool tone = command == 2;
        const size_t limit = tone ? 4800 : (command == 1 || command == 4) ? min(samples, size_t(8 * 8000)) : samples;
        log_i("AUDIO_START command=%u samples=%u", command, unsigned(limit));
        digitalWrite(1, LOW); // Board amplifier is active low.
        vTaskDelay(pdMS_TO_TICKS(30));
        bool card_played = false;
        if (command == 3 || command == 4) {
            card_played = play_card_mp3(request.path, command == 4, tx, stopped, volume);
            file_failed = !card_played;
            if (!card_played) log_w("CARD_AUDIO fallback=embedded");
        }
        for (size_t pos = 0; !card_played && pos < limit && !stopped; ) {
            size_t count = min(size_t(256), limit - pos);
            const auto source = reinterpret_cast<const int16_t *>(adhan_start);
            for (size_t i = 0; i < count; ++i) {
                size_t index = pos + i;
                int32_t sample = source[index];
                if (tone) {
                    const bool gap = index >= 1760 && index < 2560;
                    float hz = index < 2560 ? 660.0f : 880.0f;
                    float envelope = min(1.0f, float(index % 2560) / 80.0f);
                    sample = gap ? 0 : int32_t(7000 * envelope * sinf(2.0f * 3.14159265f * hz * index / 8000));
                }
                int16_t v = sample * volume.load() / 100;
                stereo[2*i] = stereo[2*i+1] = v;
            }
            size_t bytes = 0;
            if (i2s_channel_write(tx, stereo, count * 4, &bytes, 1000) != ESP_OK || bytes != count * 4) {
                log_e("Adhan I2S write failed");
                break;
            }
            pos += count;
        }
        memset(stereo, 0, sizeof(stereo));
        for (int i = 0; i < 5; ++i) {
            size_t written;
            i2s_channel_write(tx, stereo, sizeof(stereo), &written, 1000);
        }
        digitalWrite(1, HIGH);
        playing = false;
        log_i("ADHAN_STOPPED");
    }
}

bool prayer_audio_init() {
    pinMode(1, OUTPUT);
    digitalWrite(1, HIGH);
    Wire.beginTransmission(0x18);
    if (Wire.endTransmission() != 0) { log_e("ES8311 missing at 0x18"); return false; }
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&channel, &tx, &rx) != ESP_OK) return false;
    i2s_std_config_t cfg = {};
    cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(8000);
    // The CPU can turn off the PLL at 40 MHz. XTAL keeps both I2S channels
    // and the ES8311 master clock running across CPU frequency changes.
    cfg.clk_cfg.clk_src = I2S_CLK_SRC_XTAL;
    cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    cfg.gpio_cfg.mclk = GPIO_NUM_17;
    cfg.gpio_cfg.bclk = GPIO_NUM_18;
    cfg.gpio_cfg.ws = GPIO_NUM_21;
    cfg.gpio_cfg.dout = GPIO_NUM_15;
    cfg.gpio_cfg.din = GPIO_NUM_16;
    if (i2s_channel_init_std_mode(tx, &cfg) != ESP_OK ||
        i2s_channel_init_std_mode(rx, &cfg) != ESP_OK ||
        i2s_channel_enable(tx) != ESP_OK || i2s_channel_enable(rx) != ESP_OK) return false;
    auto codec = es8311_create(0, 0x18);
    es8311_clock_config_t clocks = {};
    clocks.mclk_from_mclk_pin = true;
    clocks.mclk_frequency = 8000 * 256;
    clocks.sample_frequency = 8000;
    if (!codec || es8311_init(codec, &clocks, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) return false;
    if (es8311_voice_volume_set(codec, 85, nullptr) != ESP_OK || es8311_voice_mute(codec, false) != ESP_OK) return false;
    if (es8311_microphone_config(codec, false) == ESP_OK &&
        es8311_microphone_gain_set(codec, ES8311_MIC_GAIN_24DB) == ESP_OK) {
        microphone_ready = xTaskCreate(microphone_task, "sound_wake", 4096, nullptr, 1, nullptr) == pdPASS;
    }
    commands = xQueueCreate(1, sizeof(AudioCommand));
    if (!commands) return false;
    ready = xTaskCreate(audio_task, "adhan", 12288, nullptr, 2, nullptr) == pdPASS;
    log_i("AUDIO_READY=%d PCM_BYTES=%u", ready, unsigned(adhan_end - adhan_start));
    log_i("MIC_READY=%d", microphone_ready);
    return ready;
}
bool prayer_audio_play(bool preview) {
    if (!ready || playing.exchange(true)) return false;
    stopped = false;
    file_failed = false;
    AudioCommand command = {};
    command.type = preview;
    if (xQueueSend(commands, &command, 0) == pdTRUE) return true;
    playing = false;
    return false;
}
bool prayer_audio_startup_tone() {
    if (!ready || playing.exchange(true)) return false;
    stopped = false;
    AudioCommand command = {};
    command.type = 2;
    if (xQueueSend(commands, &command, 0) == pdTRUE) return true;
    playing = false;
    return false;
}
bool prayer_audio_play_file(const char *path, bool preview) {
    if (!path || !path[0]) return prayer_audio_play(preview);
    if (strlen(path) >= 256 || strncmp(path, "/adhan/", 7) != 0 || strstr(path, "..")) return false;
    if (!ready || playing.exchange(true)) return false;
    stopped = false;
    file_failed = false;
    AudioCommand command = {};
    command.type = preview ? 4 : 3;
    strlcpy(command.path, path, sizeof(command.path));
    if (xQueueSend(commands, &command, 0) == pdTRUE) return true;
    playing = false;
    return false;
}
const char *prayer_audio_error() {
    return file_failed ? "تعذر تشغيل الملف؛ استُخدم الأذان المدمج" : "";
}
void prayer_audio_stop() { stopped = true; }
bool prayer_audio_playing() { return playing; }
bool prayer_audio_ready() { return ready; }
void prayer_audio_volume(uint8_t percent) { volume = min(percent, uint8_t(100)); }
bool prayer_microphone_ready() { return microphone_ready; }
uint32_t prayer_microphone_last_read() { return last_mic_read.load(); }
void prayer_microphone_sensitivity(uint8_t percent) { sensitivity = min(percent, uint8_t(100)); }
uint32_t prayer_microphone_last_sound() { return last_sound; }
uint16_t prayer_microphone_level() { return microphone_level; }
#endif
