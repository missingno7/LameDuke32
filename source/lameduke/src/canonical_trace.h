#pragma once

#include <cstdint>

namespace lameduke
{

bool canonicalOpen(const char *path, uint32_t count);
bool canonicalStep(uint32_t cursor, const uint8_t input[8]);
bool canonicalClose();
} // namespace lameduke
