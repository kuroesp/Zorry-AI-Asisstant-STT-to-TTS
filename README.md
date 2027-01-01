
<div align ="center">
  
  # 🤖 Zorry AI-Asisstant-STT to TTS v0.3.1
  ### Real-time Edge Voice System


  <img src="img/preview (1).jpg" width="400">

  
</div>

## UPDATE!

- Version configuration
- Increasing voltage stability with capacitor
- Audio capturing 20 seconds
- Adding Audio store in SD Card
- Dual-voltage configuration (3 volt & 5 volt)

## ✨ Table of Contents
- [Update](#update)
- [Why this project exists?](#%E2%80%8D-why-this-project-exists)
- [Project Introduction](#-project-introduction)
- [Features](#ⓘ-features)
- [Hardware & Software](#%EF%B8%8F-hardware--software)
- [API AI Services](#-ai-api-services)
- [Voice Asisstant Architecture](#_-voice-asisstant-architecture)
- [Pin Connections](#-pin-connections)
- [Documentation](#documentation)


## 👨🏻‍💻 Why this project exists? 

Most AI assistants are designed to provide answers and execute tasks, but often lack continuous understanding of their users. They rarely maintain meaningful context about a user's experiences, knowledge, preferences, and individual ways of thinking. Zorry AI was created to bridge this gap by developing a personal assistant that understands its user and adapts over time. It aims to support continuous learning, problem-solving, and productivity through personalized interactions. Rather than replacing human intelligence, Zorry is designed to enhance human capabilities and encourage independent thinking. Ultimately, this project explores how AI can become a long-term companion in learning, creating, and personal development.


## ֎🇦🇮 Project Introduction

Zorry AI Assistant is a project that integrates three AI API services into a single system. It uses an ESP32 microcontroller connected to Wi-Fi to enable real-time audio streaming and communication with AI services.

As a result, Zorry AI Assistant is capable of having simple conversations, helping users complete basic tasks, and supporting the development of good habits.

With a Voice Activity Detection (VAD) system, the AI can detect when the user is speaking or silent, reducing unnecessary audio data transmission to API servers.

Additionally, Zorry features an **SD Card-based Audio Store** that temporarily stores captured audio data before sending it for speech recognition. This provides a more structured audio handling process and helps manage audio buffering independently of the API communication process.


## ⓘ Features
- Wake word detection
- Real-time audio processing
- Memory Storage
- Manual input user data

## 🛠️ Hardware & Software 
### Hardware : 
- ESP32
- INMP441 (MIC)
- MAX98357A (i2s Speaker)
- Micro SD Card Adapter (Memory Place)
- Micro SD Card 16GB (Memory)
- Speaker 3 Watt & 8 Ohm (Speaker
- Wire : (Male to Male), (Male to Female)
- USB Cable
- Breadboard (Terminal)
- 2 Capacitor 100 µF
- Adapter 12V

### Software : 
- Visual Studio Code
- Platformio
- CMD
- Python

## 🌐 AI API Services 
- OpenRouter -> GrogCloud API (STT) 
- OpenRouter -> Qwen API (LLM)
- Microsoft Edge API (TTS)

## >_ Voice Asisstant Architecture

Zorry AI Assistant operates through a continuous listening and response cycle. The ESP32 manages audio capture, Voice Activity Detection (VAD), SD Card storage, and communication with external AI services.

### 1. System Initialization

When the ESP32 receives power through USB, the system starts its initialization process.

The following components are initialized:

- **I2S Microphone:** Initializes the INMP441 microphone for audio input.
- **I2S Speaker:** Initializes the audio output interface connected to the MAX98357A amplifier.
- **SD Card:** Initializes the storage system for temporary audio recording and persistent memory.
- **Wi-Fi:** Establishes an internet connection to communicate with external AI services.

Once initialization is complete, the system enters Listening Mode.

### 2. Audio Capture & Voice Activity Detection

The microphone continuously captures audio input while the system is in Listening Mode.

The VAD system analyzes incoming audio to distinguish between speech and silence.

- If valid speech is detected, audio recording continues.
- If silence is detected, the system waits for speech activity or determines when the current speech segment has ended.
- The recording process automatically stops when the configured recording limit is reached.

This mechanism helps reduce unnecessary audio processing and API requests.

### 3. Audio Storage (SD Card)

During audio capture, the recorded audio samples are written directly to the SD Card through the Audio Store module.

Instead of keeping the entire recording in RAM, the system uses the SD Card as temporary audio storage.

Once the speech segment is completed, the Audio Store finalizes the recording and makes the audio file available for further processing.

This approach helps manage memory usage on the ESP32, which has limited RAM capacity.

### 4. Speech-to-Text Processing (Groq Cloud API)

After recording is completed, the system checks whether the captured audio contains valid speech and meets the minimum audio size requirement.

If the recording is valid, the ESP32 sends the stored audio file to the Groq Cloud API.

The speech recognition service converts the recorded audio into text.

The resulting transcription becomes the input prompt for the next AI processing stage.

### 5. AI Response Generation (Qwen API)

The transcribed text is passed to the AI client module, which communicates with the Qwen API.

During this stage, the system also incorporates relevant information from the Core Memory stored on the SD Card.

The AI uses the provided user input and available memory context to generate a response.

This allows Zorry to provide more context-aware interactions rather than processing each conversation as an isolated request.

### 6. Response Processing

After receiving the AI response, the system processes the returned data into a clean text string.

The response is extracted from the API result and prepared for the Text-to-Speech stage.

This ensures that the TTS module receives readable text rather than the raw API response structure.

### 7. Text-to-Speech Processing (Microsoft Edge TTS)

The ESP32 forwards the generated response to the external TTS server through the `streamTTS()` function.

The server uses Microsoft Edge TTS to generate speech from the received text.

The generated audio is processed into PCM audio data for playback through the ESP32 audio output interface.

This architecture separates speech generation from the ESP32, reducing the computational workload on the microcontroller.

### 8. Audio Output (MAX98357A & Speaker)

The processed PCM audio is transmitted to the MAX98357A amplifier through the I2S interface.

The amplifier drives the connected speaker, converting the digital audio stream into audible sound.

At this stage, Zorry delivers its response through voice output.

### 9. Continuous Listening Cycle

After the response has been delivered, the system performs a short delay and re-establishes its Wi-Fi connection if necessary.

It then returns to the main listening loop.

The entire process repeats:

**Listen → Detect Speech → Store Audio → Speech-to-Text → AI Response → Text-to-Speech → Audio Output → Listen Again.**

This continuous cycle allows Zorry AI Assistant to interact with users through voice-based conversations.

## 🔌 Pin Connections

### Adaptor (Buck converter) - Breadboard : 
| Adaptor | Breadboard | 
|-------|------------|
| VIN | First Red Rail |
| GND | First Blue Rail | 

### INMP441 - ESP32 :
|INMP441 PIN | ESP32 PIN | Descriptions |
|------------|-----------|--------------|
| VDD | 3.3V | Do not 5V! | 
| GND | GND | Put in Breadboar | 
| L/R | GND | Left Channel Select, put in ESP32 GND | 
| SD | D32 | Serial Data | 
| WS | D15 | L/R Clock | 
| SCK | D14 | Serial Clock | 

### Micro SD Adapter - EPS32 : 
|Micro SD Adapter PIN | ESP32 PIN | Description | 
|---------------------|-----------|-------------|
| VCC | VIN | Put in Breadboard |
| GND | GND | Put in Breadboard | 
| CS | D5 | Card Data |
| MISO | D19 | Output data |
| MOSI | D23 | Input data |
| SCK | D18 | Serial Clock |

### MAX98357A - ESP32 : 
| MAX98357A PIN | ESP32 PIN | Description | 
|---------------|-----------|-------------|
| VIN | 5V Current | Put in Breadboard | 
| GND | GND | Put in Breadboard |
| LRC | D25 | L/R Clock | 
| BCLK | D26 | Bit Clock | 
| DIN | D22 | Receive data | 
| GAIN | Floating | GND -> LOW, FOAT -> MEDIUM, 3.3V -> HIGH |
| SD | Floating | Shutdown Mode | 

DISCLAIMER 
The version on the device may change over time, I am using the version below.

1. PlatformIO Core v6.2.0
2. PlatformIO Home v3.4.4
3. Visual Studio Code v1.150.1
4. Python v3.11.7
   
## Documentation

### FIRST PROTOTYPE :

https://drive.google.com/drive/folders/1DZ1QAIjztMoVRdQa7Pb4-hZ1vtHJfEHd








