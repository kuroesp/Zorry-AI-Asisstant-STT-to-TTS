
#include "ai_client.h"
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <memory.h>
#include "secrets.h"

#define AI_HOST  "openrouter.ai" 
#define AI_PATH  "/api/v1/chat/completions"
#define AI_MODEL "qwen/qwen-2.5-72b-instruct" // if u wanna change model of ai u can as you want


String sendToAI(String userText) {

  String systemPrompt = buildSystemPrompt(userText);
  systemPrompt +=
    "\n\nATURAN JAWABAN: Jawabanmu akan diucapkan lewat speaker. "
    "Gunakan bahasa Indonesia lisan yang santai dan jelas. "
    "Jawab maksimal 3 kalimat pendek. "
    "Jangan pakai markdown, daftar bernomor, poin, simbol, atau emoji. "
    "Kalau topiknya panjang, beri ringkasannya saja lalu tawarkan untuk lanjut.";

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(15000);

  Serial.println("🌐 Connecting AI...");

  if (!client.connect(AI_HOST, 443)) {
    Serial.println("❌ AI connect failed");
    return "ERROR: connect failed";
  }

  // ================= BUILD JSON =================
  DynamicJsonDocument doc(systemPrompt.length() + userText.length() + 1024);
  doc["model"]      = AI_MODEL;
  doc["max_tokens"] = 400;

  JsonArray messages = doc.createNestedArray("messages");

  JsonObject sys = messages.createNestedObject();
  sys["role"]    = "system";
  sys["content"] = systemPrompt;

  JsonObject usr = messages.createNestedObject();
  usr["role"]    = "user";
  usr["content"] = userText;

  String reqBody;
  serializeJson(doc, reqBody);

  // ================= HTTP REQUEST (1.0 = tanpa chunked) =================
  client.print("POST " + String(AI_PATH) + " HTTP/1.0\r\n");
  client.print("Host: " + String(AI_HOST) + "\r\n");
  client.print("Authorization: Bearer " + String(OPENROUTER_API_KEY) + "\r\n");
  client.print("Content-Type: application/json\r\n");
  client.print("Content-Length: " + String(reqBody.length()) + "\r\n");
  client.print("Connection: close\r\n\r\n");
  client.print(reqBody);

  // ================= TUNGGU RESPON =================
  unsigned long timeout = millis() + 15000;
  while (!client.available() && millis() < timeout) {
    delay(10);
  }

  if (!client.available()) {
    Serial.println("❌ No response");
    client.stop();
    return "ERROR: no response";
  }

  // ================= LEWATI HEADER =================
  bool isChunked = false;
  while (client.connected()) {
    String line = client.readStringUntil('\n');
    line.trim();
    if (line.indexOf("Transfer-Encoding: chunked") >= 0) isChunked = true;
    if (line.length() == 0) break;
  }

  Serial.printf("📦 Chunked: %s\n", isChunked ? "YES" : "NO");

  // ================= BACA BODY =================
  String body = "";
  timeout = millis() + 15000;

  if (isChunked) {
    while (millis() < timeout) {
      if (!client.available()) {
        if (!client.connected()) break;
        delay(5);
        continue;
      }

      String sizeLine = client.readStringUntil('\n');
      sizeLine.trim();
      if (sizeLine.length() == 0) continue;

      long chunkSize = strtol(sizeLine.c_str(), NULL, 16);
      if (chunkSize == 0) break;   // chunk terakhir

      for (long i = 0; i < chunkSize && millis() < timeout; i++) {
        while (!client.available() && millis() < timeout) delay(1);
        if (client.available()) body += (char)client.read();
      }
      client.readStringUntil('\n');  // CRLF setelah chunk
    }
  } else {
    while (millis() < timeout) {
      while (client.available()) body += (char)client.read();
      if (!client.connected()) break;
      delay(5);
    }
  }

  client.stop();

  if (body.length() == 0) {
    Serial.println("❌ Empty body");
    return "ERROR: empty";
  }

  // ================= AMBIL JSON =================
  int start = body.indexOf('{');
  int end   = body.lastIndexOf('}');
  if (start == -1 || end <= start) {
    Serial.println("❌ Invalid JSON block");
    return "ERROR: invalid json";
  }

  String jsonStr = body.substring(start, end + 1);

  // ================= PARSE =================
  DynamicJsonDocument res(8192);
  DeserializationError err = deserializeJson(res, jsonStr);

  if (err) {
    Serial.print("❌ JSON parse error: ");
    Serial.println(err.c_str());
    Serial.println("JSON string: " + jsonStr.substring(0, 200));
    return "ERROR: parse";
  }

  if (!res["choices"][0]) {
    Serial.println("❌ No choices in response");
    return "ERROR: no choices";
  }

  // ================= LOG PENYEBAB PEMOTONGAN =================
  // finish=length -> kena max_tokens, finish=stop -> model memang selesai
  const char* finish = res["choices"][0]["finish_reason"] | "?";
  int outTokens      = res["usage"]["completion_tokens"] | 0;

  String reply = res["choices"][0]["message"]["content"] | "";
  reply.trim();

  Serial.printf("[AI] finish=%s  completion_tokens=%d  chars=%d\n",
                finish, outTokens, (int)reply.length());

  if (reply.length() == 0) {
    return "ERROR: empty reply";
  }

  Serial.println("🤖 AI OK: " + reply.substring(0, 50));

  // ================= UPDATE MEMORY =================
  static int unsavedCount = 0;
  unsavedCount++;
  if (unsavedCount >= 5) {
    updateContext(userText, reply);
    updateConversationCount();
    unsavedCount = 0;
  }

  return reply;
}
