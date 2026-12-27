from flask import Flask, request, Response
import edge_tts            # Microsoft TTS Engine
from gtts import gTTS      # cadangan kalau edge-tts gagal
import asyncio             # untuk jalankan fungsi async
import io                  # buffer di memori
import re                  # membersihkan teks
import subprocess          # jalankan ffmpeg
import traceback
import numpy as np         # validasi audio data

app = Flask(__name__)

VOICE = "id-ID-ArdiNeural"
MAX_PERCOBAAN = 2


# ================= BERSIHKAN TEKS =================
# membuang markdown, simbol, dan emoji supaya enak dibacakan
def bersihkan_teks(text):
    text = re.sub(r"```.*?```", " ", text, flags=re.S)                     # blok kode
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)                   # link -> teksnya
    text = re.sub(r"^\s*(#{1,6}|[-*•>])\s+", "", text, flags=re.M)         # heading, bullet
    text = re.sub(r"[*_`#|~]", "", text)                                   # sisa simbol
    text = re.sub(r"[\U0001F000-\U0001FAFF\u2600-\u27BF\uFE0F]", "", text)  # emoji
    text = re.sub(r"\s*\n\s*", ". ", text.strip())                         # enter -> jeda
    text = re.sub(r"([.:!?,;])(\s*\.)+", r"\1", text)                      # titik dobel
    return re.sub(r"\s+", " ", text).strip()


# ================= TTS =================
# mengubah teks menjadi mp3
async def generate_edge_mp3(text, rate="-10%", pitch="+5Hz"):
    communicate = edge_tts.Communicate(
        text,
        VOICE,
        rate=rate,       # kecepatan bicara
        pitch=pitch,     # nada suara
        volume="+20%"    # keras suara
    )
    audio_buffer = io.BytesIO()

    async for chunk in communicate.stream():
        if chunk["type"] == "audio":
            audio_buffer.write(chunk["data"])

    return audio_buffer.getvalue()


def generate_tts_mp3(text):
    for percobaan in range(1, MAX_PERCOBAAN + 1):
        try:
            data = asyncio.run(generate_edge_mp3(text))
            if data:
                return data
            print(f"❌ edge-tts audio kosong (percobaan {percobaan})")
        except Exception as e:
            print(f"❌ edge-tts gagal (percobaan {percobaan}): {e}")

    print("⚠️ Pakai cadangan gTTS")
    buf = io.BytesIO()
    gTTS(text=text, lang="id").write_to_fp(buf)
    return buf.getvalue()


# ================= MP3 -> PCM =================
# mengubah mp3 jadi PCM sekaligus merapikan suaranya
def mp3_to_pcm(mp3_data):

    if mp3_data is None or len(mp3_data) < 10:
        print("❌ MP3 kosong sebelum ffmpeg")
        return b""

    process = subprocess.Popen(
        [
            "ffmpeg",
            "-hide_banner",
            "-loglevel", "error",
            "-i", "pipe:0",
            "-af",
            "afftdn=nf=-25,"                  # 1. noise reduction
            "highpass=f=180,"                 # 2. buang bass rumble
            "lowpass=f=10000,"                # 3. buang frekuensi tinggi berlebih
            "equalizer=f=300:t=q:w=1:g=-4,"   # 4. kurangi boxy
            "equalizer=f=1000:t=q:w=1:g=-2,"  # 5. kurangi nasal
            "equalizer=f=3000:t=q:w=1:g=+4,"  # 6. perjelas vokal
            "equalizer=f=5000:t=q:w=1:g=+2,"  # 7. ketajaman vokal
            "equalizer=f=6500:t=q:w=1:g=-5,"  # 8. kurangi sibilance
            "equalizer=f=8000:t=q:w=1:g=-4,"
            "volume=1.5,"                     # 9. gain
            "alimiter=limit=0.9:level=false", # 10. tahan puncak supaya tidak pecah
            "-f", "s16le",
            "-acodec", "pcm_s16le",
            "-ar", "24000",
            "-ac", "1",
            "pipe:1"
        ],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE
    )

    pcm_data, ffmpeg_err = process.communicate(input=mp3_data)

    if not pcm_data:
        print("❌ FFmpeg gagal convert!")
        print(ffmpeg_err.decode("utf-8", errors="ignore"))
        return b""

    arr = np.frombuffer(pcm_data, dtype=np.int16)

    if np.count_nonzero(arr) == 0:
        print("❌ PCM kosong setelah convert!")
        return b""

    print(f"✅ PCM OK: {len(pcm_data)} bytes | {len(arr)} samples")
    return pcm_data


# ================= ROUTE =================
@app.route("/tts", methods=["POST"])
def tts():

    data = request.get_json(silent=True)
    if not data or "text" not in data:
        print("❌ JSON rusak:", request.get_data())
        return {"error": "bad json"}, 400

    text = bersihkan_teks(data["text"])
    if not text:
        return {"error": "no text"}, 400
    print(f"\n🗣 TTS: {text}")

    try:
        mp3_data = generate_tts_mp3(text)
        if len(mp3_data) == 0:
            return {"error": "mp3 empty"}, 500
        print(f"🎧 MP3: {len(mp3_data)} bytes")

        pcm_data = mp3_to_pcm(mp3_data)
        if len(pcm_data) == 0:
            return {"error": "pcm empty"}, 500

        return Response(
            pcm_data,
            mimetype="application/octet-stream",
            headers={"Content-Length": str(len(pcm_data))}
        )

    except Exception as e:
        print(traceback.format_exc())
        return {"error": str(e)}, 500


# ================= PING =================
@app.route("/ping")
def ping():
    return {"status": "ok"}


if __name__ == "__main__":
    print("=== TTS SERVER STARTED ===")
    print(f"Voice: {VOICE}")
    app.run(host="0.0.0.0", port=5050, debug=False)
