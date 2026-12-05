#pragma once
#include <stdint.h>

// Parses a single plain decimal `#define FIRMWARE_VERSION <n>` line.
bool parseFirmwareVersion(const char *config, uint32_t &version);
