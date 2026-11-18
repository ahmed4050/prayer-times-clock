#pragma once
#include <Arduino.h>
#include <FS.h>
#include <vector>
String adhan_card_scan();
const std::vector<String>& adhan_card_files();
bool adhan_card_open(const char *path, File &file);
void adhan_card_close(File &file);
