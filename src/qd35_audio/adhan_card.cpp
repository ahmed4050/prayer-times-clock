#ifdef PRAYER_PORTRAIT
#include "adhan_card.h"
#include <SD_MMC.h>
#include <algorithm>
static SemaphoreHandle_t card_mutex;
static std::vector<String> files;
static bool mounted;
static bool lock_card() {
    if (!card_mutex) card_mutex = xSemaphoreCreateMutex();
    return card_mutex && xSemaphoreTake(card_mutex, 0) == pdTRUE;
}
const std::vector<String>& adhan_card_files() { return files; }
bool adhan_card_open(const char *path, File &file) {
    if (!lock_card()) return false;
    if (mounted) { file = SD_MMC.open(path, FILE_READ); if (file && !file.isDirectory()) return true; }
    file.close(); xSemaphoreGive(card_mutex); return false;
}
void adhan_card_close(File &file) { file.close(); xSemaphoreGive(card_mutex); }


String adhan_card_scan() {
    // LCDWiki ES3C35P: SDMMC CLK=5, CMD=4, DATA0=6.
    // One-bit mode avoids touching the remaining SD data pins.
    if (!lock_card()) return "أوقف الصوت قبل تحديث القائمة";
    files.clear(); mounted = false;
    SD_MMC.end();
    if (!SD_MMC.setPins(5, 4, 6) || !SD_MMC.begin("/sdcard", true, false, 10000)) {
        log_w("ADHAN_CARD mount_failed");
        xSemaphoreGive(card_mutex);
        return "تعذر قراءة البطاقة";
    }
    mounted = true;
    log_i("ADHAN_CARD mounted size_mb=%llu", SD_MMC.cardSize() / (1024ULL * 1024));
    File directory = SD_MMC.open("/adhan", FILE_READ);
    if (!directory || !directory.isDirectory()) {
        directory.close();
        xSemaphoreGive(card_mutex);
        log_w("ADHAN_CARD directory_missing_or_not_directory");
        return "أنشئ مجلد adhan في البطاقة";
    }
    String result = "ملفات مجلد adhan\n";
    unsigned count = 0;
    for (File file = directory.openNextFile(); file; file = directory.openNextFile()) {
        String filename = file.name();
        String extension = filename;
        extension.toLowerCase();
        if (!file.isDirectory() && (extension.endsWith(".mp3"))) {
            uint8_t header[16];
            const size_t read = file.read(header, sizeof(header));
            log_i("ADHAN_CARD file=%s bytes=%u read=%u", filename.c_str(), unsigned(file.size()), unsigned(read));
            if (read) {
                files.push_back(String("/adhan/") + filename.substring(filename.lastIndexOf('/') + 1));
                ++count;
                if (result.length() < 3500) result += filename + "\n";
            }
        }
        file.close();
    }
    directory.close();
    std::sort(files.begin(), files.end(), [](const String &a, const String &b) { return a.compareTo(b) < 0; });
    xSemaphoreGive(card_mutex);
    log_i("ADHAN_CARD readable_files=%u", count);
    if (!count) return "لا توجد ملفات MP3 قابلة للقراءة";
    return result;
}
#endif
