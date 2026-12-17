#!/usr/bin/env python3
"""Analyse audio à faible latence et envoi UDP vers l'ESP32.

Le paquet décrit le rythme et l'énergie. Il ne contient aucune consigne
angulaire. Spotify joué sur ce PC se lit via le moniteur PipeWire, pas via
un microphone et pas en contournant un DRM.
"""

from __future__ import annotations

import argparse
import math
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
import wave
from collections import deque
from pathlib import Path
from urllib.parse import urlparse

import numpy as np

PACKET = struct.Struct("<4sBBHII fHH ffffff hH")
assert PACKET.size == 52
# Un datagramme par fenêtre audio, environ 11 ms.
SEND_INTERVAL_S = 0.010

BLOCKED_HOSTS = (
    "spotify.com",
    "scdn.co",
    "youtube.com",
    "youtu.be",
    "googlevideo.com",
    "music.apple.com",
    "deezer.com",
    "tidal.com",
    "soundcloud.com",
    "amazon.",
    "qobuz.com",
)
AUDIO_SUFFIXES = (".wav", ".flac", ".ogg", ".mp3", ".aiff", ".aif")


def refuse_protected(url: str) -> None:
    host = urlparse(url).netloc.lower()
    if any(part in host for part in BLOCKED_HOSTS):
        raise SystemExit(
            "URL refusée : pas d'extraction d'un flux protégé. "
            "Passez un fichier que vous avez le droit de lire, ou le moniteur PipeWire."
        )


def download_audio(url: str) -> Path:
    refuse_protected(url)
    path = urlparse(url).path.lower()
    request = urllib.request.Request(url, headers={"User-Agent": "DancingRobotAudio/1.0"})
    with urllib.request.urlopen(request, timeout=30) as response:
        kind = response.headers.get("Content-Type", "").split(";")[0].strip().lower()
        if not kind.startswith("audio/") and not path.endswith(AUDIO_SUFFIXES):
            raise SystemExit(f"contenu refusé ({kind or 'inconnu'}) : fichier audio direct seulement")
        length = response.headers.get("Content-Length")
        if length is not None and int(length) > 40_000_000:
            raise SystemExit("fichier trop gros")
        suffix = next((item for item in AUDIO_SUFFIXES if path.endswith(item)), ".audio")
        handle = tempfile.NamedTemporaryFile(prefix="dancing-audio-", suffix=suffix, delete=False)
        total = 0
        while True:
            chunk = response.read(65536)
            if not chunk:
                break
            total += len(chunk)
            if total > 40_000_000:
                handle.close()
                Path(handle.name).unlink(missing_ok=True)
                raise SystemExit("fichier trop gros")
            handle.write(chunk)
        handle.close()
        return Path(handle.name)


def load_audio(path: Path) -> tuple[np.ndarray, int]:
    try:
        import soundfile as sf

        audio, sample_rate = sf.read(str(path), always_2d=False, dtype="float32")
    except Exception:
        if path.suffix.lower() != ".wav":
            raise SystemExit("décodage impossible : installez soundfile, ou passez un WAV") from None
        with wave.open(str(path), "rb") as handle:
            sample_rate = handle.getframerate()
            channels = handle.getnchannels()
            width = handle.getsampwidth()
            raw = handle.readframes(handle.getnframes())
        if width != 2:
            raise SystemExit("WAV 16 bits attendu")
        audio = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
        if channels > 1:
            audio = audio.reshape(-1, channels)
    if audio.ndim > 1:
        audio = audio.mean(axis=1)
    return np.ascontiguousarray(audio, dtype=np.float32), int(sample_rate)


class Tracker:
    def __init__(self, sample_rate: int, hop: int) -> None:
        self.sample_rate = sample_rate
        self.hop = hop
        self.history: deque[float] = deque(maxlen=max(32, int(6.0 * sample_rate / hop)))
        self.previous = None
        self.phase = 0.0
        self.period = 0.5
        self.confidence = 0.0
        self.ceil = {"low": 1e-6, "mid": 1e-6, "high": 1e-6, "loud": 1e-6, "flux": 1e-6}
        self.last_tempo = 0.0
        self.elapsed = 0.0
        self.sequence = 0
        self.beat_tick = False

    def _band(self, magnitude: np.ndarray, freqs: np.ndarray, start: float, stop: float) -> float:
        mask = (freqs >= start) & (freqs < stop)
        if not np.any(mask):
            return 0.0
        return float(np.mean(magnitude[mask]))

    def _normalize(self, name: str, value: float) -> float:
        self.ceil[name] = max(value, self.ceil[name] * 0.995, 1e-6)
        return float(np.clip(value / self.ceil[name], 0.0, 1.0))

    def _tempo(self) -> None:
        values = np.asarray(self.history, dtype=np.float32)
        if values.size < 64:
            self.confidence = 0.0
            return
        centered = values - float(np.mean(values))
        if float(np.max(np.abs(centered))) < 1e-8:
            self.confidence = 0.0
            return
        corr = np.correlate(centered, centered, mode="full")
        corr = corr[corr.size // 2 :]
        hop_s = self.hop / self.sample_rate
        min_lag = max(1, int(round((60.0 / 180.0) / hop_s)))
        max_lag = min(corr.size - 1, int(round((60.0 / 60.0) / hop_s)))
        if max_lag <= min_lag:
            self.confidence = 0.0
            return
        window = corr[min_lag : max_lag + 1]
        lag = min_lag + int(np.argmax(window))
        peak = float(corr[lag])
        mean = float(np.mean(np.abs(window))) + 1e-9
        self.confidence = float(np.clip((peak / mean - 1.0) / 3.0, 0.0, 1.0))
        if self.confidence >= 0.2:
            period = lag * hop_s
            self.period = 0.85 * self.period + 0.15 * period

    def feed(self, samples: np.ndarray) -> bytes:
        window = np.hanning(samples.size).astype(np.float32)
        spectrum = np.abs(np.fft.rfft(samples * window))
        freqs = np.fft.rfftfreq(samples.size, 1.0 / self.sample_rate)
        low = self._normalize("low", self._band(spectrum, freqs, 20.0, 150.0))
        mid = self._normalize("mid", self._band(spectrum, freqs, 150.0, 2000.0))
        high = self._normalize("high", self._band(spectrum, freqs, 2000.0, min(8000.0, self.sample_rate / 2)))
        loud = self._normalize("loud", float(np.sqrt(np.mean(samples * samples) + 1e-12)))
        flux = 0.0
        if self.previous is not None and self.previous.shape == spectrum.shape:
            flux = float(np.mean(np.maximum(spectrum - self.previous, 0.0)))
        self.previous = spectrum
        flux_n = self._normalize("flux", flux)
        self.history.append(flux)
        recent = np.asarray(list(self.history)[-32:], dtype=np.float32)
        median = float(np.median(recent)) if recent.size else 0.0
        onset = float(np.clip((flux - median) / (median + 1e-6) / 4.0, 0.0, 1.0))

        hop_s = samples.size / self.sample_rate
        self.elapsed += hop_s
        if self.elapsed - self.last_tempo >= 0.5:
            self.last_tempo = self.elapsed
            self._tempo()
        previous_phase = self.phase
        self.phase = math.fmod(self.phase + hop_s / max(self.period, 0.2), 1.0)
        self.beat_tick = previous_phase > 0.8 and self.phase < 0.2
        if onset > 0.65 and self.confidence >= 0.35 and (self.phase < 0.12 or self.phase > 0.88):
            self.phase = 0.0 if self.phase > 0.5 else self.phase * 0.5

        self.sequence = (self.sequence + 1) & 0xFFFFFFFF
        period_ms = int(np.clip(round(self.period * 1000.0), 200, 2000))
        predict = -1
        if self.confidence >= 0.55:
            predict = int(np.clip(round((1.0 - self.phase) * period_ms), 0, 4000))
        flags = (1 if onset >= 0.6 else 0) | (2 if self.beat_tick else 0)
        return PACKET.pack(
            b"DBAR",
            1,
            flags,
            0,
            self.sequence,
            int(time.monotonic() * 1000.0) & 0xFFFFFFFF,
            float(self.phase),
            period_ms,
            int(np.clip(round(self.confidence * 1000.0), 0, 1000)),
            low,
            mid,
            high,
            loud,
            flux_n,
            onset,
            predict,
            0,
        )


class Sink:
    def __init__(self, node_name: str, description: str, channels: int) -> None:
        self.node_name = node_name
        self.description = description
        self.channels = channels


def inspect_sink(target: str) -> Sink:
    try:
        text = subprocess.check_output(["wpctl", "inspect", target], text=True, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError) as exc:
        raise SystemExit("wpctl ne peut pas lire la sortie audio PipeWire") from exc
    fields: dict[str, str] = {}
    for line in text.splitlines():
        if " = " not in line:
            continue
        key, value = line.split(" = ", 1)
        fields[key.strip().lstrip("*").strip()] = value.strip().strip('"')
    name = fields.get("node.name", "")
    if not name:
        raise SystemExit("sortie audio introuvable")
    channels = int(fields.get("audio.channels", "2") or "2")
    return Sink(name, fields.get("node.description", name), max(1, min(channels, 8)))


def sink_ids() -> list[str]:
    try:
        status = subprocess.check_output(["wpctl", "status"], text=True)
    except (OSError, subprocess.CalledProcessError) as exc:
        raise SystemExit("wpctl ne peut pas lister les sorties PipeWire") from exc
    found: list[str] = []
    in_sinks = False
    for line in status.splitlines():
        if "Sinks:" in line and "endpoint" not in line.lower():
            in_sinks = True
            continue
        if not in_sinks:
            continue
        if "├─" in line or "└─" in line:
            break
        match = re.search(r"(\d+)\.\s+", line)
        if match:
            found.append(match.group(1))
    return found


def choose_sink(query: str | None) -> Sink:
    if query is None or query.lower() == "monitor":
        return inspect_sink("@DEFAULT_AUDIO_SINK@")
    needle = query.lower()
    for sink_id in sink_ids():
        sink = inspect_sink(sink_id)
        if needle in sink.description.lower() or needle in sink.node_name.lower():
            return sink
    raise SystemExit(f"aucune sortie ne contient {query!r}. Essayez --list-devices.")


def list_devices() -> None:
    for sink_id in sink_ids():
        sink = inspect_sink(sink_id)
        print(f"{sink.description}  [{sink.channels} canaux]  {sink.node_name}")


class Pace:
    def __init__(self) -> None:
        self.next_send = 0.0

    def send(self, sock: socket.socket, target: tuple[str, int], packet: bytes) -> None:
        now = time.monotonic()
        # La fenêtre audio dure 11 ms. On accepte un envoi 2 ms en avance
        # pour rester sur 22 ms au lieu de sauter à 32 ms.
        if self.next_send and now + 0.002 < self.next_send:
            return
        sock.sendto(packet, target)
        base = self.next_send if self.next_send else now
        self.next_send = base + SEND_INTERVAL_S
        if self.next_send < now:
            self.next_send = now + SEND_INTERVAL_S


def send_loop(samples: np.ndarray, sample_rate: int, hop: int, sock: socket.socket, target: tuple[str, int],
              play: bool) -> None:
    import sounddevice as sd

    tracker = Tracker(sample_rate, hop)
    pace = Pace()
    output = None
    if play:
        output = sd.OutputStream(samplerate=sample_rate, channels=1, dtype="float32", blocksize=hop)
        output.start()
    next_tick = time.monotonic()
    hop_s = hop / sample_rate
    for start in range(0, samples.size - hop, hop):
        block = samples[start : start + hop]
        pace.send(sock, target, tracker.feed(block))
        if output is not None:
            output.write(block.reshape(-1, 1))
        next_tick += hop_s
        delay = next_tick - time.monotonic()
        if delay > 0:
            time.sleep(delay)
    if output is not None:
        output.stop()
        output.close()


def capture_loop(sink: Sink, hop: int, sock: socket.socket, target: tuple[str, int]) -> None:
    sample_rate = 48000
    command = [
        "pw-cat",
        "-r",
        "-P",
        "stream.capture.sink=true",
        "--target",
        sink.node_name,
        "--format",
        "f32",
        "--rate",
        str(sample_rate),
        "--channels",
        str(sink.channels),
        "--latency",
        str(hop),
        "-",
    ]
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    tracker = Tracker(sample_rate, hop)
    pace = Pace()
    need = hop * sink.channels * 4
    print(
        f"écoute le moniteur « {sink.description} », un paquet / 11 ms vers {target[0]}:{target[1]}",
        flush=True,
    )
    try:
        if process.stdout is None:
            raise SystemExit("capture PipeWire impossible")
        while True:
            pending = bytearray()
            while len(pending) < need:
                piece = process.stdout.read(need - len(pending))
                if not piece:
                    raise SystemExit("capture PipeWire interrompue")
                pending.extend(piece)
            block = np.frombuffer(pending, dtype=np.float32).reshape(hop, sink.channels).mean(axis=1)
            pace.send(sock, target, tracker.feed(np.ascontiguousarray(block)))
    finally:
        process.terminate()
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            process.kill()


def main() -> None:
    parser = argparse.ArgumentParser(description="Envoie le rythme du son joué sur ce PC au robot.")
    parser.add_argument("--host", default="dancingrobot.local")
    parser.add_argument("--port", type=int, default=4210)
    parser.add_argument("--device", help="morceau du nom de la sortie PipeWire. Défaut : la sortie en cours")
    parser.add_argument("--list-devices", action="store_true")
    parser.add_argument("--file", type=Path, help="fichier audio local autorisé")
    parser.add_argument("--url", help="URL http(s) d'un fichier audio direct, sans DRM")
    parser.add_argument("--play", action="store_true", help="joue aussi le fichier pendant l'analyse")
    parser.add_argument("--hop", type=int, default=512)
    args = parser.parse_args()
    if args.list_devices:
        list_devices()
        return
    if args.port < 1024 or args.port > 65535:
        raise SystemExit("port invalide")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    target = (args.host, args.port)
    if args.url:
        path = download_audio(args.url)
        audio, sample_rate = load_audio(path)
        send_loop(audio, sample_rate, args.hop, sock, target, args.play)
        return
    if args.file:
        audio, sample_rate = load_audio(args.file)
        send_loop(audio, sample_rate, args.hop, sock, target, args.play)
        return
    capture_loop(choose_sink(args.device), args.hop, sock, target)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\narrêt")
