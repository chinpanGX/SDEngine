"""QueryAudioClipResult の期待値（audio_clip_results.json）を、音を作った式から計算する。

音のファイルは読まない。エンジンの出力も写さない。標準のライブラリだけを使う。
使い方: python Tests/Data/Protocol/make_audio_clip_results.py
"""

import json
import math
import pathlib

SAMPLE_RATE = 48000
PEAK_COUNT = 256
LONG_FRAMES = SAMPLE_RATE * 12


def quantize(value):
    # 16 ビットの WAV が持つ値の、絶対値。
    return abs(round(value * 32767) / 32768)


def sine(frame):
    return 0.5 * math.sin(2.0 * math.pi * 440.0 * frame / SAMPLE_RATE)


def growing_sine(frame):
    return 0.9 * (frame / LONG_FRAMES) * math.sin(2.0 * math.pi * 440.0 * frame / SAMPLE_RATE)


def peaks(frame_count, wave):
    values = [quantize(wave(frame)) for frame in range(frame_count)]
    result = []
    for index in range(PEAK_COUNT):
        begin = index * frame_count // PEAK_COUNT
        end = max(begin + 1, (index + 1) * frame_count // PEAK_COUNT)
        result.append(round(min(max(values[begin:end]), 1.0), 6))
    return result


def found(frame_count, wave):
    return {
        "found": True,
        "error": "",
        "lengthSeconds": frame_count / SAMPLE_RATE,
        "frequency": SAMPLE_RATE,
        "channelCount": 1,
        "peaks": peaks(frame_count, wave),
    }


def main():
    results = {}
    for extension in ("wav", "ogg", "mp3", "flac"):
        results[f"sine440_mono.{extension}"] = found(SAMPLE_RATE, sine)
    results["long_12s.wav"] = found(LONG_FRAMES, growing_sine)
    results["broken.wav"] = {
        "found": False,
        "error": "ファイルが途中で切れているか、壊れている",
        "lengthSeconds": 0.0,
        "frequency": 0,
        "channelCount": 0,
        "peaks": [],
    }
    target = pathlib.Path(__file__).with_name("audio_clip_results.json")
    with open(target, "w", encoding="utf-8", newline="\n") as file:
        json.dump(results, file, ensure_ascii=False, indent=1)
        file.write("\n")


if __name__ == "__main__":
    main()
