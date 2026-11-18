#pragma once
#include <driver/i2s_std.h>
#include <atomic>
bool play_card_mp3(const char *path, bool preview, i2s_chan_handle_t tx,
                   const std::atomic<bool> &stopped, const std::atomic<uint8_t> &volume);
