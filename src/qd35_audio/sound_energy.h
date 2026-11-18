#pragma once
#include <stddef.h>
#include <stdint.h>

// DC-free variance numerator. Integer accumulation avoids software double
// arithmetic on the ESP32-S3. Supports up to 160 samples per slot here.
constexpr uint64_t sound_variance_numerator(int64_t sum, uint64_t square_sum, size_t count) {
    return count * square_sum - uint64_t(sum * sum);
}
