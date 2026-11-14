#pragma once
#include <stdint.h>
bool prayer_audio_init();
bool prayer_audio_play(bool preview = false);
bool prayer_audio_startup_tone();
void prayer_audio_stop();
bool prayer_audio_playing();
bool prayer_audio_ready();
void prayer_audio_volume(uint8_t percent);
bool prayer_microphone_ready();
void prayer_microphone_sensitivity(uint8_t percent);
uint32_t prayer_microphone_last_sound();
uint16_t prayer_microphone_level();
