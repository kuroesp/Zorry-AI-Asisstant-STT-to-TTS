#pragma once
#include <Arduino.h>
#include "driver/i2s.h"

// ── MIC (INMP441) → I2S_NUM_0, RX saja ──
#define MIC_I2S_PORT  I2S_NUM_0
#define MIC_BCLK      14   // SCK mic
#define MIC_WS        15   // WS mic
#define MIC_DIN       32   // SD mic (data out dari mic)

// ── SPEAKER (MAX98357A) → I2S_NUM_1, TX saja (dipakai file lain) ──
#define SPK_I2S_PORT  I2S_NUM_1
#define SPK_BCLK      26
#define SPK_WS        25
#define SPK_DOUT      22

#define SAMPLE_RATE   16000
#define BUFFER_SIZE   512

extern bool hasValidSpeech;

bool initMic();   // return true kalau berhasil
void useMic();

int   getEnergy(int16_t* data, int len);
float getVariance(int16_t* data, int len);

typedef void (*AudioCallback)(int16_t* data, size_t length);
void recordAudioStream(AudioCallback callback, int duration_seconds);
