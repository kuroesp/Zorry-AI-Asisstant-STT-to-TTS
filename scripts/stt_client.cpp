

#include "stt_client.h"
#include "audio_capture.h"   // SAMPLE_RATE
#include "secrets.h"         // GROQ_API_KEY, lihat catatan di bawah
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

#define STT_HOST          "api.groq.com"
#define STT_PATH          "/openai/v1/audio/transcriptions"
#define STT_MODEL         "whisper-large-v3-turbo"
#define STT_TIMEOUT_MS    15000
#define STT_MAX_ATTEMPTS  2
#define NO_SPEECH_LIMIT   0.6f

// ================= HALLUCINATION FILTER =================
// Membuang hasil yang kosong, terlalu pendek, atau kata umum yang sering muncul
// dari Whisper saat audionya hening/noise (misalnya "terima kasih", "intro").
bool isHallucination(String text) {
  String lower = text;
  lower.toLowerCase();
  lower.trim();

  if (lower.length() < 2) return true;

  bool hasLetter = false;
  for (size_t i = 0; i < lower.length(); i++) {
    if (isAlpha(lower[i])) { hasLetter = true; break; }
  }
  if (!hasLetter) return true;

  const char* blacklist[] = {
    "you", "the", "thank you", "thanks", "bye",
    "okay", "ok", "subscribe", "intro",
    "terima kasih", "terima kasih.", "terimakasih", "terimakasih.",
    "sampai jumpa", "sampai jumpa."
  };
  for (size_t i = 0; i < sizeof(blacklist) / sizeof(blacklist[0]); i++) {
    if (lower == String(blacklist[i])) return true;
  }
  return false;
}

// ================= WAV HEADER =================
// Mengubah PCM mentah menjadi header WAV 44 byte (16 kHz, mono, 16-bit)
void writeWavHeader(uint8_t* header, int dataSize) {
  int sampleRate    = SAMPLE_RATE;
  int numChannels   = 1;
  int bitsPerSample = 16;
  int byteRate      = sampleRate * numChannels * bitsPerSample / 8;
  int blockAlign    = numChannels * bitsPerSample / 8;
  int fileSize      = dataSize + 36;

  memcpy(header + 0,  "RIFF", 4);
  header[4] = fileSize & 0xFF;        header[5] = (fileSize >> 8) & 0xFF;
  header[6] = (fileSize >> 16) & 0xFF; header[7] = (fileSize >> 24) & 0xFF;
  memcpy(header + 8,  "WAVE", 4);
  memcpy(header + 12, "fmt ", 4);

  header[16] = 16; header[17] = 0; header[18] = 0; header[19] = 0;   // ukuran chunk fmt
  header[20] = 1;  header[21] = 0;                                    // PCM
  header[22] = numChannels; header[23] = 0;

  header[24] = sampleRate & 0xFF;        header[25] = (sampleRate >> 8) & 0xFF;
  header[26] = (sampleRate >> 16) & 0xFF; header[27] = (sampleRate >> 24) & 0xFF;

  header[28] = byteRate & 0xFF;        header[29] = (byteRate >> 8) & 0xFF;
  header[30] = (byteRate >> 16) & 0xFF; header[31] = (byteRate >> 24) & 0xFF;

  header[32] = blockAlign; header[33] = 0;
  header[34] = bitsPerSample; header[35] = 0;

  memcpy(header + 36, "data", 4);
  header[40] = dataSize & 0xFF;        header[41] = (dataSize >> 8) & 0xFF;
  header[42] = (dataSize >> 16) & 0xFF; header[43] = (dataSize >> 24) & 0xFF;
}

// ================= BACA RESPON HTTP =================
// Membaca status code, melewati header, lalu mengambil seluruh body.
// Body dari Groq biasanya chunked, jadi JSON diambil dari '{' sampai '}' terakhir.
static String readHttpResponse(WiFiClientSecure& client, int& status) {
  status = -1;
  unsigned long deadline = millis() + STT_TIMEOUT_MS;

  // baris pertama: "HTTP/1.1 200 OK"
  bool gotStatus = false;
  while (millis() < deadline) {
    if (!client.available()) {
      if (!client.connected()) break;
      delay(5);
      continue;
    }
    String line = client.readStringUntil('\n');
    line.trim();
    if (!gotStatus) {
      if (line.length() >= 12) status = line.substring(9, 12).toInt();
      gotStatus = true;
      continue;
    }
    if (line.length() == 0) break;   // baris kosong = akhir header
  }

  // body
  String body;
  body.reserve(2048);
  while (millis() < deadline) {
    while (client.available()) body += (char)client.read();
    if (!client.connected() && !client.available()) break;
    delay(5);
  }
  return body;
}

static String extractJson(const String& body) {
  int s = body.indexOf('{');
  int e = body.lastIndexOf('}');
  if (s < 0 || e < s) return "";
  return body.substring(s, e + 1);
}

// ================= SEND TO STT =================
// Alur: konek ke Groq -> kirim WAV (multipart) -> cek status HTTP -> parse JSON -> filter -> kembalikan teks.
// Gagal mengembalikan "" (bukan string error), supaya tidak ikut terkirim ke AI.
String sendToSTT(uint8_t* data, size_t length) {
  if (length == 0) return "";

  for (int attempt = 1; attempt <= STT_MAX_ATTEMPTS; attempt++) {

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(15);

    Serial.printf("Connecting to Groq (attempt %d)...\n", attempt);
    if (!client.connect(STT_HOST, 443)) {
      Serial.println("❌ Gagal konek ke Groq");
      delay(1000);
      continue;   // hanya koneksi yang di-retry
    }
    Serial.println("Connected!");

    uint8_t wavHeader[44];
    writeWavHeader(wavHeader, length);

    String boundary = "ESP32Boundary12345";

    String filePart =
      "--" + boundary + "\r\n"
      "Content-Disposition: form-data; name=\"file\"; filename=\"audio.wav\"\r\n"
      "Content-Type: audio/wav\r\n\r\n";

    String modelPart =
      "\r\n--" + boundary + "\r\n"
      "Content-Disposition: form-data; name=\"model\"\r\n\r\n"
      + String(STT_MODEL) + "\r\n";

    String langPart =
      "--" + boundary + "\r\n"
      "Content-Disposition: form-data; name=\"language\"\r\n\r\n"
      "id\r\n";

    String formatPart =
      "--" + boundary + "\r\n"
      "Content-Disposition: form-data; name=\"response_format\"\r\n\r\n"
      "verbose_json\r\n";

    String closingPart = "--" + boundary + "--\r\n";

    size_t totalBody = filePart.length() + sizeof(wavHeader) + length
                     + modelPart.length() + langPart.length()
                     + formatPart.length() + closingPart.length();

    // ===== HEADER HTTP =====
    client.print("POST " + String(STT_PATH) + " HTTP/1.1\r\n");
    client.print("Host: " + String(STT_HOST) + "\r\n");
    client.print("Authorization: Bearer " + String(GROQ_API_KEY) + "\r\n");
    client.print("Content-Type: multipart/form-data; boundary=" + boundary + "\r\n");
    client.print("Content-Length: " + String(totalBody) + "\r\n");
    client.print("Connection: close\r\n\r\n");

    // ===== BODY =====
    client.print(filePart);
    client.write(wavHeader, sizeof(wavHeader));

    const size_t chunkSize = 1024;
    for (size_t i = 0; i < length; i += chunkSize) {
      size_t sendSize = min(chunkSize, length - i);
      client.write(data + i, sendSize);
      delay(1);
    }

    client.print(modelPart);
    client.print(langPart);
    client.print(formatPart);
    client.print(closingPart);
    Serial.println("Audio terkirim...");

    // ===== RESPON =====
    int status = -1;
    String body = readHttpResponse(client, status);
    client.stop();

    Serial.printf("[STT] HTTP %d  (body %d byte)\n", status, body.length());

    if (status == 429) {
      Serial.println("❌ Rate limit / kuota habis: " + body);
      return "";
    }
    if (status == 401 || status == 403) {
      Serial.println("❌ API key ditolak: " + body);
      return "";
    }
    if (status >= 500) {
      Serial.println("⚠️ Server Groq error, coba lagi");
      delay(1000);
      continue;
    }
    if (status != 200) {
      Serial.println("❌ Respon tidak terduga: " + body);
      return "";
    }

    // ===== PARSE JSON (hanya field yang dibutuhkan, hemat RAM) =====
    String json = extractJson(body);
    if (json.length() == 0) {
      Serial.println("❌ JSON tidak ditemukan dalam respon");
      return "";
    }

    StaticJsonDocument<256> filter;
    filter["text"] = true;
    filter["segments"][0]["no_speech_prob"] = true;

    DynamicJsonDocument doc(4096);
    DeserializationError err = deserializeJson(
      doc, json, DeserializationOption::Filter(filter));
    if (err) {
      Serial.printf("❌ JSON error: %s\n", err.c_str());
      return "";
    }

    // ===== CEK NO SPEECH =====
    // Kalau semua segmen didominasi "tidak ada ucapan", hasil dibuang
    JsonArray segs = doc["segments"].as<JsonArray>();
    if (!segs.isNull() && segs.size() > 0) {
      int noSpeechCount = 0;
      for (JsonObject s : segs) {
        if ((s["no_speech_prob"] | 0.0f) > NO_SPEECH_LIMIT) noSpeechCount++;
      }
      if (noSpeechCount == (int)segs.size()) {
        Serial.println("❌ Whisper: tidak ada ucapan");
        return "";
      }
    }

    // ===== AMBIL TEKS =====
    String text = doc["text"] | "";
    text.trim();
    Serial.println("[STT] text: \"" + text + "\"");

    if (isHallucination(text)) {
      Serial.println("⚠️ Hasil difilter sebagai halusinasi");
      return "";
    }
    return text;
  }

  Serial.println("❌ Gagal konek setelah beberapa percobaan");
  return "";
}
