#include "tts_client.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include "driver/i2s.h"

#define TTS_SERVER_IP    "192.168.1.13"   // IP PC yang menjalankan server.py
#define TTS_SERVER_PORT  5050
#define TTS_TIMEOUT_MS   90000            // server butuh waktu membuat audio

#define I2S_SPK_PORT I2S_NUM_1
#define SPK_BCLK     26
#define SPK_WS       25
#define SPK_DOUT     22
#define SPK_RATE     24000                // harus sama dengan -ar di server.py
#define SPK_VOLUME   1.0f                 // 1.0 = asli

// ================= TES SPEAKER =================
void testSpeaker() {
  Serial.println("🔊 Test tone...");
  static int16_t buf[240];                // 10 ms pada 24 kHz
  float ph = 0;
  size_t written = 0;

  for (int b = 0; b < 100; b++) {         // sekitar 1 detik
    for (int i = 0; i < 240; i++) {
      buf[i] = (int16_t)(8000.0f * sinf(ph));
      ph += 2.0f * PI * 440.0f / SPK_RATE;
      if (ph > 2.0f * PI) ph -= 2.0f * PI;
    }
    i2s_write(I2S_SPK_PORT, buf, sizeof(buf), &written, portMAX_DELAY);
  }
  delay(200);
  i2s_zero_dma_buffer(I2S_SPK_PORT);
  Serial.println("✅ Test selesai");
}

// ================= INIT SPEAKER =================
void initI2SSpeaker() {
  Serial.println("🔧 Init I2S Speaker...");

  i2s_config_t config = {
    .mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate          = SPK_RATE,
    .bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format       = I2S_CHANNEL_FMT_ONLY_RIGHT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count        = 16,
    .dma_buf_len          = 512,
    .use_apll             = false,
    .tx_desc_auto_clear   = true,
    .fixed_mclk           = 0
  };

  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = SPK_BCLK;
  pins.ws_io_num    = SPK_WS;
  pins.data_out_num = SPK_DOUT;
  pins.data_in_num  = I2S_PIN_NO_CHANGE;

  esp_err_t e1 = i2s_driver_install(I2S_SPK_PORT, &config, 0, NULL);
  esp_err_t e2 = i2s_set_pin(I2S_SPK_PORT, &pins);
  Serial.printf("[SPK INIT] install=%s pin=%s\n",
                esp_err_to_name(e1), esp_err_to_name(e2));
  i2s_zero_dma_buffer(I2S_SPK_PORT);
}

// ================= BACA 1 BARIS =================
static bool readLine(WiFiClient& client, String& line) {
  line = "";
  unsigned long start = millis();
  while (millis() - start < TTS_TIMEOUT_MS) {
    if (client.available()) {
      char c = client.read();
      if (c == '\n') { line.trim(); return true; }
      line += c;
    } else if (!client.connected()) {
      return false;
    } else {
      delay(2);
    }
  }
  return false;
}

// ================= STREAM TTS =================
bool streamTTS(String text) {
  WiFiClient client;

  Serial.println("🌐 Connecting TTS...");
  if (!client.connect(TTS_SERVER_IP, TTS_SERVER_PORT)) {
    Serial.println("❌ Gagal konek ke server TTS");
    return false;
  }

  // JSON dibuat ArduinoJson, jadi enter, kutip, dan "\" otomatis di-escape
  DynamicJsonDocument doc(text.length() + 256);
  doc["text"] = text;
  String body;
  serializeJson(doc, body);

  client.print("POST /tts HTTP/1.0\r\n");
  client.print("Host: " TTS_SERVER_IP "\r\n");
  client.print("Content-Type: application/json\r\n");
  client.print("Content-Length: " + String(body.length()) + "\r\n");
  client.print("Connection: close\r\n\r\n");
  client.print(body);

  // ===== TUNGGU BALASAN PERTAMA =====
  unsigned long mulai = millis();
  String line;
  if (!readLine(client, line)) {
    Serial.printf("❌ Server tidak membalas setelah %lu ms (WiFi status %d)\n",
                  millis() - mulai, WiFi.status());
    client.stop();
    return false;
  }
  Serial.printf("⏱ Balasan setelah %lu ms\n", millis() - mulai);

  int status = line.length() >= 12 ? line.substring(9, 12).toInt() : -1;

  // ===== LEWATI HEADER =====
  bool headerOk = false;
  while (readLine(client, line)) {
    if (line.length() == 0) { headerOk = true; break; }
  }
  if (!headerOk || status != 200) {
    Serial.printf("❌ TTS HTTP %d, lihat terminal server.py\n", status);
    client.stop();
    return false;
  }

  // ===== STREAM PCM =====
  static uint8_t buf[1024];
  int leftover = 0;
  size_t totalBytes = 0;
  unsigned long lastData = millis();

  Serial.println("🔊 Streaming PCM...");
  while (client.connected() || client.available()) {
    if (client.available() <= 0) {
      if (millis() - lastData > TTS_TIMEOUT_MS) break;
      delay(1);
      continue;
    }

    int got = client.read(buf + leftover, sizeof(buf) - leftover);
    if (got <= 0) continue;
    lastData = millis();

    int total   = got + leftover;
    int aligned = total & ~1;
    int16_t* pcm = (int16_t*)buf;

    for (int i = 0; i < aligned / 2; i++) {
      int32_t v = (int32_t)(pcm[i] * SPK_VOLUME);
      pcm[i] = (int16_t)constrain(v, -32768, 32767);
    }

    size_t written = 0;
    i2s_write(I2S_SPK_PORT, buf, aligned, &written, portMAX_DELAY);
    totalBytes += aligned;

    leftover = total - aligned;
    if (leftover) buf[0] = buf[aligned];
  }

  client.stop();
  delay(200);                          // biarkan ekor audio selesai diputar
  i2s_zero_dma_buffer(I2S_SPK_PORT);

  Serial.printf("✅ TTS selesai, %u byte\n", (unsigned)totalBytes);
  return totalBytes > 0;
}
