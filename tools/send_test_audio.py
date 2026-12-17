"""Send test audio from this PC to an intercom unit, as if another unit were
calling it. Tests the speaker and the "Voice coming from" screen without a
second unit.

    python tools/send_test_audio.py 192.168.0.51
    python tools/send_test_audio.py 192.168.0.51 --say "Dinner is ready"
    python tools/send_test_audio.py 192.168.0.51 --wav message.wav

With no --say or --wav it plays a short rising scale. --say uses Windows'
built-in voice. A --wav file must be 16 kHz, 16-bit, mono.
"""

import argparse
import math
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
import wave

RATE = 16000
CHUNK = 320                     # samples per packet, 20 ms
PORT = 3333
HEADER = bytes([ord("I"), ord("C"), 1, 0])


def scale() -> list[int]:
    samples = []
    for note in [0, 2, 4, 5, 7, 9, 11, 12]:
        freq = 440 * 2 ** (note / 12)
        n = int(RATE * 0.25)
        for i in range(n):
            fade = min(1.0, i / 400, (n - i) / 400)
            samples.append(int(8000 * fade * math.sin(2 * math.pi * freq * i / RATE)))
    return samples


def read_wav(path: str) -> list[int]:
    with wave.open(path, "rb") as w:
        if w.getframerate() != RATE or w.getsampwidth() != 2 or w.getnchannels() != 1:
            sys.exit(f"{path} must be 16 kHz, 16-bit, mono")
        data = w.readframes(w.getnframes())
    return list(struct.unpack(f"<{len(data) // 2}h", data))


def speak(text: str) -> list[int]:
    path = os.path.join(tempfile.gettempdir(), "intercom-say.wav")
    script = (
        "Add-Type -AssemblyName System.Speech;"
        "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer;"
        "$f = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000,"
        "[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,"
        "[System.Speech.AudioFormat.AudioChannel]::Mono);"
        f"$s.SetOutputToWaveFile('{path}', $f);"
        "$s.Speak($env:INTERCOM_SAY); $s.Dispose()"
    )
    env = dict(os.environ, INTERCOM_SAY=text)
    subprocess.run(["powershell", "-NoProfile", "-Command", script], check=True, env=env)
    try:
        return read_wav(path)
    finally:
        os.remove(path)


def highpass(samples: list[int], cutoff: float) -> list[int]:
    """Second-order Butterworth high-pass filter."""
    w = 2 * math.pi * cutoff / RATE
    alpha = math.sin(w) / math.sqrt(2)
    cos_w = math.cos(w)
    a0 = 1 + alpha
    b0, b1, b2 = (1 + cos_w) / 2 / a0, -(1 + cos_w) / a0, (1 + cos_w) / 2 / a0
    a1, a2 = -2 * cos_w / a0, (1 - alpha) / a0
    x1 = x2 = y1 = y2 = 0.0
    out = []
    for x in samples:
        y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, x, y1, y
        out.append(int(y))
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("unit_ip", help="IP address of the unit, e.g. 192.168.0.51")
    parser.add_argument("--say", help="text to speak with Windows' voice")
    parser.add_argument("--wav", help="16 kHz 16-bit mono WAV file to play")
    parser.add_argument("--level", type=int, default=25,
                        help="loudest point as a %% of full scale (default 25, about "
                             "what the mic sends for normal speech)")
    parser.add_argument("--highpass", type=int, default=0,
                        help="cut bass below this many Hz first, e.g. 300")
    args = parser.parse_args()

    if args.wav:
        samples = read_wav(args.wav)
    elif args.say:
        samples = speak(args.say)
    else:
        samples = scale()
    if args.highpass:
        samples = highpass(samples, args.highpass)
    peak = max(1, max(abs(s) for s in samples))
    gain = 32767 * args.level / 100 / peak
    samples = [max(-32768, min(32767, int(s * gain))) for s in samples]
    samples += [0] * (-len(samples) % CHUNK)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    print(f"Sending {len(samples) / RATE:.1f} s of audio to {args.unit_ip}")
    start = time.perf_counter()
    for n, i in enumerate(range(0, len(samples), CHUNK)):
        chunk = samples[i:i + CHUNK]
        sock.sendto(HEADER + struct.pack(f"<{CHUNK}h", *chunk), (args.unit_ip, PORT))
        # Send in real time: one 20 ms packet every 20 ms.
        delay = start + (n + 1) * CHUNK / RATE - time.perf_counter()
        if delay > 0:
            time.sleep(delay)
    print("Done")


if __name__ == "__main__":
    main()
