#pragma once
#include <cstdint>

void wifi_init(void);
bool wifi_wait_connected(uint32_t timeout_ms);
