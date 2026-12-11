# ESP32-S3 Speech Recognition Device

Standalone voice device on **ESP32-S3-DevKitC-1** (PlatformIO / Arduino-ESP32):
records speech from an INMP441 microphone, sends it to a LAN server for
speech-to-text, and plays back the server's spoken reply through a MAX98357A
I2S speaker. Status is shown on the onboard NeoPixel LED.

Wi-Fi credentials and the server endpoint are **not hardcoded** in the
firmware — Wi-Fi is provisioned through a captive portal and the server is
auto-discovered at runtime over UDP (see below).

## Hardware

| Peripheral | Connection |
|---|---|
| INMP441 microphone (I2S0) | BCLK=GPIO4, WS=GPIO5, SD=GPIO6 |
| MAX98357A speaker (I2S1) | BCLK=GPIO15, LRC=GPIO16, DIN=GPIO17 |
| Onboard NeoPixel LED | GPIO48 |
| BOOT button | GPIO0 (used for Wi-Fi reset, hold ≥ 3 s) |

Board config (`platformio.ini`): `esp32-s3-devkitc-1`, PSRAM enabled
(`BOARD_HAS_PSRAM`, `qio_opi` memory type — the 20 s recording buffer is
PSRAM-backed). Audio is 16 kHz mono; recordings are uploaded as WAV
(max 20 s, ~500 ms minimum speech, ends after ~1.6 s of silence, with a
300 ms pre-buffer so word onsets are not clipped).

## Build & Flash

```sh
pio run                 # build
pio run -t upload       # flash
pio device monitor      # serial log @ 115200 baud
```

Dependencies (`lib_deps`): `bblanchon/ArduinoJson @ ^7.4.2`,
`tzapu/WiFiManager @ ^2.0.17`. The device boots normally with no USB serial
monitor attached (no `while (!Serial)` waits).

## Wi-Fi Provisioning (WiFiManager captive portal)

- On first boot (no saved credentials) the device starts a **non-blocking**
  SoftAP **`ESP32S3-Setup`** at `192.168.4.1`. Join it from a phone/laptop
  and submit your Wi-Fi SSID/password; credentials are stored in NVS.
- The portal never stalls the main loop (`setConfigPortalBlocking(false)`,
  `setConfigPortalTimeout(0)`, serviced via `wm.process()` each iteration).
  Entering a wrong password keeps the portal open for retry
  (`setBreakAfterConfig(false)`); the `ESP32S3-Setup` AP stops broadcasting
  as soon as the STA connection succeeds.
- **Reset Wi-Fi:** hold the **BOOT button (GPIO0) for ≥ 3 seconds after
  boot**. This clears saved credentials and reopens the setup portal.
  (GPIO0 is only sampled after boot completes, so power-on strapping /
  download mode are unaffected.)

## Server Discovery (UDP beacon)

The firmware does not contain a server IP/port. While Wi-Fi is connected it
listens on **UDP port 4210** for server beacons and derives the endpoint
from them:

| Byte | Meaning |
|---|---|
| 0 | `0xAA` (magic) |
| 1 | `0x55` (magic) |
| 2 | `0x01` (protocol version) |
| 3–4 | HTTP service port, `uint16_t` big-endian: `(buf[3] << 8) \| buf[4]` |

The server IPv4 is taken from the packet's source address (`remoteIP()`).
Discovery expires if no valid beacon arrives within **15000 ms**; a
successful HTTP response (transcribe 200, or audio playback) also refreshes
the timer since it proves the server is reachable. Invalid/stray packets
are discarded. The server must broadcast this frame (LAN broadcast to
port 4210) at an interval well under 15 s, e.g. port 8000 = `1F 40`:

```python
import socket, time
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
pkt = bytes([0xAA, 0x55, 0x01, 0x1F, 0x40])  # service port 8000
while True:
    s.sendto(pkt, ("255.255.255.255", 4210)); time.sleep(2)
```

Audio processing, uploads, and playback only run while **Wi-Fi is connected
AND a server is discovered**. While offline/undiscovered the LED shows
error-red and I2S reads are skipped so the captive portal stays responsive.

## Server API Contract

`POST http://<serverIP>:<serverPort>/transcribe`

- Body: WAV audio (16 kHz, mono, 16-bit PCM)
- Headers: `Content-Type: audio/wav`, `X-Device-Token: esp32-local-token`
  (token is defined in `include/SpeechClient.h` — keep server/client in sync)

Expected JSON response:

```json
{
  "success": true,
  "ignored": false,
  "text": "transcript",
  "reply": "spoken reply",
  "has_audio": true,
  "audio_url": "http://<any-host>/path/reply.wav"
}
```

- `ignored: true` → recording treated as noise; device returns to idle.
- `has_audio: true` → the reply audio at `audio_url` is streamed to the
  speaker (device rewrites the URL authority to the discovered
  `serverIP:serverPort`, preserving the path; relative paths are prefixed).
  The audio must be 16 kHz / 16-bit / mono WAV (44-byte header is skipped).
  Playback volume defaults to 0.5 (`SpeakerManager::setVolume()`).

## LED Status

| LED | State |
|---|---|
| Blue (static) | Idle / listening for voice |
| Green (static) | Recording |
| Yellow (static) | Uploading / processing |
| Magenta (static) | Playing server reply audio |
| Blue (blinks ×3) | Reply received (no audio) |
| Red (static) | Error — includes Wi-Fi disconnected or server not discovered |

## Project Layout

```
platformio.ini              # board, deps (ArduinoJson, WiFiManager), PSRAM flags
src/main.cpp                # setup/loop, WiFiManager portal, UDP discovery, GPIO0 reset
include/AudioManager.h      # INMP441 I2S capture, VAD, WAV buffer in PSRAM
include/SpeechClient.h      # POST /transcribe to discovered endpoint, JSON parsing
include/SpeakerManager.h    # MAX98357A streaming playback from URL
include/LedManager.h        # onboard NeoPixel status LED (non-blocking)
```

## Troubleshooting

- **Red LED, never uploads:** either Wi-Fi is not connected (re-provision via
  `ESP32S3-Setup` / hold BOOT ≥ 3 s) or no beacon is arriving. Check the
  serial log for `Server discovered: <ip>:<port>` vs
  `Server beacon lost - discovery expired`, and confirm the server broadcasts
  UDP 4210 on the same LAN (AP/client isolation and broadcast filtering can
  block it).
- **Wrong network / stale credentials:** hold BOOT ≥ 3 s after boot to wipe
  NVS credentials and reopen the portal.
- **Server IP changed:** nothing to reconfigure — the next beacon updates the
  endpoint automatically.

## Known Limitations

- The transcribe POST and speaker playback are still blocking HTTP calls;
  portal/UDP/button are serviced every loop iteration but not during an
  in-progress POST/playback (bounded by the existing HTTP timeouts).
- If audio hardware initialization fails at boot, the firmware halts in a
  retry loop (pre-existing behavior).
- The `X-Device-Token` value remains a firmware-side constant; rotate it in
  `include/SpeechClient.h` together with the server.
