#pragma once
// FreeInk's frontlight driver logs through a header that CrossFade supplies. This is ours.
#include <Arduino.h>
#define LOG_INF(tag, fmt, ...) Serial.printf("[%s] " fmt "\n", tag, ##__VA_ARGS__)
#define LOG_ERR(tag, fmt, ...) Serial.printf("[%s] error: " fmt "\n", tag, ##__VA_ARGS__)
#define LOG_DBG(tag, fmt, ...) do { } while (0)
