// src/prepare_shaders.c, for the text and the question on iOS (src/ios_loading.c)
#pragma once
#include <stdint.h>
typedef struct {
    int running, stopping;
    uint32_t done, started_at, total;   // pipelines; started_at: done when this session began
} DetroitPreparation;
DetroitPreparation detroit_preparation(void);
void detroit_stop_preparing(void);
int detroit_ask_to_prepare(uint32_t done, uint32_t total);   // iOS: waits for the player's answer
