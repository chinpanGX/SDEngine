"""音のテストの見本を作る。ビルドとテストでは使わない。

使い方: python make_audio_samples.py
ffmpeg（libvorbis、libmp3lame、flac）が PATH に要る。
作るもの: sine440_mono と sine440_stereo を .wav / .ogg / .mp3 / .flac で 8 個。
1 秒、48000 Hz、16 ビット、440 Hz。モノラルは大きさ 0.5。ステレオは左 0.5、右 0.25。
"""

import math
import struct
import subprocess
import wave
from pathlib import Path

SAMPLE_RATE = 48000
FREQUENCY = 440.0
# ステレオの左右を違う大きさにする。左右を入れ替える誤りを、テストで見分けるため。
CHANNEL_AMPLITUDES = {"sine440_mono": [0.5], "sine440_stereo": [0.5, 0.25]}
ENCODERS = {".ogg": ["-c:a", "libvorbis", "-q:a", "6"], ".mp3": ["-c:a", "libmp3lame", "-b:a", "192k"], ".flac": ["-c:a", "flac"]}


def write_wav(path: Path, amplitudes: list[float]) -> None:
    frames = bytearray()
    for i in range(SAMPLE_RATE):
        value = math.sin(2.0 * math.pi * FREQUENCY * i / SAMPLE_RATE)
        for amplitude in amplitudes:
            frames += struct.pack("<h", round(value * amplitude * 32767.0))
    with wave.open(str(path), "wb") as file:
        file.setnchannels(len(amplitudes))
        file.setsampwidth(2)
        file.setframerate(SAMPLE_RATE)
        file.writeframes(bytes(frames))


def main() -> None:
    folder = Path(__file__).resolve().parent
    for name, amplitudes in CHANNEL_AMPLITUDES.items():
        wav_path = folder / (name + ".wav")
        write_wav(wav_path, amplitudes)
        for extension, encoder in ENCODERS.items():
            # 作るたびに同じバイト列になるよう、道具の名前と日付を書かせない。
            subprocess.run(
                ["ffmpeg", "-y", "-loglevel", "error", "-i", str(wav_path), "-map_metadata", "-1",
                 "-fflags", "+bitexact", "-flags:a", "+bitexact", *encoder, str(folder / (name + extension))],
                check=True,
            )


if __name__ == "__main__":
    main()
