#pragma once
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <ArduinoJson.h>

// ===== PIN SD (sesuai wiring) =====
#define SD_CS    5
#define SD_SCK   18
#define SD_MISO  19
#define SD_MOSI  23

extern bool sdReady;

// ===== FILE PATHS =====
#define CORE_MEMORY_FILE     "/core.json"      // identitas dasar
#define CONTEXT_MEMORY_FILE  "/context.json"   // konteks percakapan aktif
#define ONDEMAND_MEMORY_FILE "/ondemand.json"  // fakta detail

bool initMemory();

// ===== LOAD PER TIPE =====
String loadCoreMemory();
String loadContextMemory();
String loadOnDemandMemory();

// ===== SAVE PER TIPE =====
bool saveCoreMemory(const String& jsonStr);
bool saveContextMemory(const String& jsonStr);
bool saveOnDemandMemory(const String& jsonStr);

// ===== BUILD PROMPT =====
// dipanggil dari ai_client.cpp
String buildSystemPrompt(String userText);   // otomatis pilih memory yang relevan

// ===== UPDATE CONTEXT =====
void updateContext(String userText, String aiReply);
void updateConversationCount();

// ===== MENU =====
String waitForInput(String prompt);
void runMemoryMenu();
void printCurrentMemory();
