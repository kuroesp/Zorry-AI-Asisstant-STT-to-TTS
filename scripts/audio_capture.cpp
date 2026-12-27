#include "audio_capture.h"
#include <math.h>

#define DEBUG_MIC 1   // set 0 setelah tuning selesai

// ================= STATE =================
bool hasValidSpeech = false;
bool speechEnded    = false;
static bool micReady   = false;
static int  noiseFloor = -1;     // -1 = belum dikalibrasi

// ================= TUNING (atur di sini) =================
const int   MIN_START_THR   = 350;   // batas bawah ambang mulai (naikkan kalau angin masih lolos)
const int   MIN_STOP_THR    = 220;   // batas bawah ambang lanjut
const float START_MULT      = 4.0f;  // ambang mulai = noise floor x ini
const float STOP_MULT       = 2.5f;  // ambang lanjut = noise floor x ini
const int   START_BLOCKS    = 3;     // blok keras berturut-turut sebelum merekam (~96 ms)
const int   MIN_SPEECH_MS   = 400;   // total ucapan minimal agar dianggap valid (buang hembusan pendek)
const int   SILENCE_MS      = 1000;  // diam sekian ms = selesai bicara
const int   PREROLL_BLOCKS  = 4;     // ~128 ms sebelum pemicu ikut dikirim

// High-pass ~300 Hz @16 kHz: membuang rumble angin dan dengung kipas
static const float HP_A = 0.894f;
static float hpPrevIn  = 0.0f;
static float hpPrevOut = 0.0f;

static int32_t raw[BUFFER_SIZE];
static int16_t temp[BUFFER_SIZE];
static int16_t preroll[PREROLL_BLOCKS][BUFFER_SIZE];

// ================= FEATURE =================
int getEnergy(int16_t* data, int len) {
  long sum = 0;
  for (int i = 0; i < len; i++) sum += abs(data[i]);
  return sum / len;
}

// ================= INIT MIC =================
bool initMic() {
  if (micReady) return true;

  i2s_config_t config = {
    .mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate          = SAMPLE_RATE,
    .bits_per_sample      = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format       = I2S_CHANNEL_FMT_ONLY_RIGHT,  // hasil tes: data ada di RIGHT
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count        = 6,
    .dma_buf_len          = BUFFER_SIZE,
    .use_apll             = false,
    .tx_desc_auto_clear   = false,
    .fixed_mclk           = 0
  };

  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = MIC_BCLK;
  pins.ws_io_num    = MIC_WS;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num  = MIC_DIN;

  esp_err_t e1 = i2s_driver_install(MIC_I2S_PORT, &config, 0, NULL);
  esp_err_t e2 = i2s_set_pin(MIC_I2S_PORT, &pins);
  Serial.printf("[MIC INIT] install=%s pin=%s\n",
                esp_err_to_name(e1), esp_err_to_name(e2));

  micReady = (e1 == ESP_OK && e2 == ESP_OK);
  return micReady;
}

void useMic() {
  if (!micReady) initMic();
  i2s_zero_dma_buffer(MIC_I2S_PORT);
  Serial.println("🎙️ MIC mode");
}

// ================= BACA 1 BLOK (+ high-pass) =================
static int readBlock() {
  size_t bytesRead = 0;
  if (i2s_read(MIC_I2S_PORT, raw, sizeof(raw), &bytesRead, portMAX_DELAY) != ESP_OK) return 0;
  int n = bytesRead / sizeof(int32_t);
  if (n == 0) return 0;

  for (int i = 0; i < n; i++) {
    float x = (float)(raw[i] >> 14);                 // skala ke ~16-bit
    float y = HP_A * (hpPrevOut + x - hpPrevIn);     // high-pass 1-pole
    hpPrevIn  = x;
    hpPrevOut = y;
    temp[i] = (int16_t)constrain((int)y, -32768, 32767);
  }
  return n;
}

// ================= KALIBRASI =================
static void calibrateNoise() {
  Serial.println("🤫 Kalibrasi, diam sekitar 1 detik...");
  long total = 0;
  int  cnt   = 0;
  for (int i = 0; i < 40; i++) {
    int n = readBlock();
    if (i >= 10 && n > 0) { total += getEnergy(temp, n); cnt++; }
  }
  noiseFloor = cnt ? total / cnt : 50;
  Serial.printf("[MIC] noise floor = %d\n", noiseFloor);
}

// ================= RECORD + VAD =================
void recordAudioStream(AudioCallback callback, int duration_seconds) {
  if (!initMic()) {
    Serial.println("❌ Mic gagal init, cek log [MIC INIT]");
    delay(1000);
    return;
  }
  useMic();
  if (noiseFloor < 0) calibrateNoise();

  const int maxSamples = SAMPLE_RATE * duration_seconds;
  int waited = 0, recorded = 0;
  int loudCount = 0, voicedMs = 0;
  int preIdx = 0, preCount = 0;
  bool speaking = false;
  unsigned long lastSpeechMs = 0;

  hasValidSpeech = false;
  speechEnded    = false;
  Serial.println("🎙️ Menunggu suara...");

  while (waited < maxSamples && recorded < maxSamples) {
    int n = readBlock();
    if (n == 0) continue;

    int energy   = getEnergy(temp, n);
    int startThr = max((int)(noiseFloor * START_MULT), MIN_START_THR);
    int stopThr  = max((int)(noiseFloor * STOP_MULT),  MIN_STOP_THR);
    bool voiced  = energy >= (speaking ? stopThr : startThr);
    int blockMs  = n * 1000 / SAMPLE_RATE;

#if DEBUG_MIC
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint >= 300) {
      lastPrint = millis();
      Serial.printf("[MIC] energy %d  floor %d  start %d  %s\n",
                    energy, noiseFloor, startThr, speaking ? "REC" : "idle");
    }
#endif

    if (!speaking) {
      waited += n;
      loudCount = voiced ? loudCount + 1 : 0;

      if (loudCount < START_BLOCKS) {               // belum cukup yakin ada ucapan
        if (!voiced) noiseFloor = (noiseFloor * 19 + energy) / 20;
        memcpy(preroll[preIdx], temp, n * sizeof(int16_t));
        preIdx = (preIdx + 1) % PREROLL_BLOCKS;
        if (preCount < PREROLL_BLOCKS) preCount++;
        continue;
      }

      // pemicu terkonfirmasi
      speaking     = true;
      lastSpeechMs = millis();
      voicedMs     = loudCount * blockMs;           // semua blok keras yang sudah terkumpul
      Serial.println("🔴 Recording...");

      // kirim audio sebelum pemicu dari yang paling lama
      for (int k = preCount; k > 0; k--) {
        int j = (preIdx - k + PREROLL_BLOCKS) % PREROLL_BLOCKS;
        if (callback) callback(preroll[j], BUFFER_SIZE);
      }
      if (voicedMs >= MIN_SPEECH_MS) hasValidSpeech = true;
    }

    recorded += n;
    if (voiced) {
      lastSpeechMs = millis();
      voicedMs    += blockMs;
      if (voicedMs >= MIN_SPEECH_MS) hasValidSpeech = true;
    }
    if (callback) callback(temp, n);

    if (millis() - lastSpeechMs >= SILENCE_MS) {
      speechEnded = true;
      break;
    }
  }
}
