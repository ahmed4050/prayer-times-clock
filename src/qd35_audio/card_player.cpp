#ifdef PRAYER_PORTRAIT
#include "card_player.h"
#include "adhan_card.h"
#include <mp3dec.h>
#include <memory>

bool play_card_mp3(const char *path, bool preview, i2s_chan_handle_t tx,
                   const std::atomic<bool> &stopped, const std::atomic<uint8_t> &volume) {
    File file;
    if (!adhan_card_open(path, file)) return false;
    std::unique_ptr<uint8_t[]> input(new (std::nothrow) uint8_t[8192]);
    std::unique_ptr<int16_t[]> pcm(new (std::nothrow) int16_t[2304]);
    HMP3Decoder decoder = MP3InitDecoder();
    bool wrote = false, failed = !input || !pcm || !decoder;
    int available = 0;
    uint32_t phase = 0, count = 0, output_count = 0;
    int64_t sum = 0;
    int16_t output[512];
    size_t used = 0;
    unsigned bad_frames = 0;
    uint8_t tag[10];
    if (file.read(tag, sizeof(tag)) == sizeof(tag) && memcmp(tag, "ID3", 3) == 0) {
        uint32_t size = (uint32_t(tag[6] & 127) << 21) | (uint32_t(tag[7] & 127) << 14) |
                        (uint32_t(tag[8] & 127) << 7) | (tag[9] & 127);
        file.seek(10 + size + ((tag[5] & 16) ? 10 : 0));
    } else file.seek(0);
    while (!failed && !stopped && (!preview || output_count < 64000)) {
        if (available < 4096 && file.available())
            available += file.read(input.get() + available, 8192 - available);
        if (available < 4) break;
        int sync = MP3FindSyncWord(input.get(), available);
        if (sync < 0) {
            input[0] = input[available - 1]; available = 1;
            if (!file.available()) break;
            continue;
        }
        if (sync) { available -= sync; memmove(input.get(), input.get() + sync, available); }
        unsigned char *cursor = input.get();
        int left = available;
        int result = MP3Decode(decoder, &cursor, &left, pcm.get(), 0);
        if (result == ERR_MP3_INDATA_UNDERFLOW && file.available() && available < 8192) {
            available += file.read(input.get() + available, 8192 - available);
            continue;
        }
        int consumed = cursor - input.get();
        if (consumed <= 0) consumed = 1;
        available -= consumed;
        memmove(input.get(), input.get() + consumed, available);
        if (result != ERR_MP3_NONE) {
            if (++bad_frames > 100) failed = true;
            continue;
        }
        bad_frames = 0;
        MP3FrameInfo info;
        MP3GetLastFrameInfo(decoder, &info);
        if (info.nChans < 1 || info.nChans > 2 || info.samprate < 8000 ||
            info.samprate > 48000 || info.outputSamps > 2304) { failed = true; break; }
        // Average samples into 8 kHz output buckets. Keep the codec and microphone
        // clocks fixed while playing mono/stereo recordings at other sample rates.
        for (int i = 0; i < info.outputSamps; i += info.nChans) {
            int32_t sample = pcm[i];
            if (info.nChans == 2) sample = (sample + pcm[i+1]) / 2;
            sum += sample; ++count; phase += 8000;
            if (phase < unsigned(info.samprate)) continue;
            phase -= info.samprate;
            int16_t value = (sum / count) * volume.load() / 100;
            sum = 0; count = 0;
            output[used++] = value; output[used++] = value; ++output_count;
            if (used == 512) {
                size_t bytes = 0;
                if (i2s_channel_write(tx, output, used * 2, &bytes, 1000) != ESP_OK || bytes != used * 2) failed = true;
                else wrote = true;
                used = 0;
            }
        }
    }
    if (used && !failed && !stopped) {
        size_t bytes = 0;
        wrote = i2s_channel_write(tx, output, used * 2, &bytes, 1000) == ESP_OK && bytes == used * 2;
    }
    if (decoder) MP3FreeDecoder(decoder);
    adhan_card_close(file);
    log_i("CARD_AUDIO file=%s output_samples=%u failed=%d stopped=%d", path, unsigned(output_count), failed, bool(stopped));
    return (wrote && !failed) || stopped;
}
#endif
