---
name: debug-cast
description: Probe Google Cast receivers (a TV, a soundbar) from the host and debug the knob's Cast volume link and TV wake-up. Use when changing components/cast, when knob volume is slow or dead, or when Play on TV cannot find or wake the TV.
---

# Debug Cast

The knob speaks Cast v2 (TLS on port 8009) for two things: stepping the volume of the receiver
named by `volume_ip`, and opening Spotify on the TV named by `tv_ip` so that it appears as a
Spotify Connect device.

## Host test

`tools/cast_host_test.sh <ip> <command>` builds `CastClient` for the host with an OpenSSL
transport and runs it against a real receiver.

| Command          | Effect                                                                 |
| ---------------- | ---------------------------------------------------------------------- |
| `status`         | Connect and print level, step, standby and the running app. Read-only. |
| `hold <seconds>` | Keep the link up and report whether it survived. Read-only.            |
| `volume <level>` | Set the absolute level, 0 to 1. Audible.                               |
| `launch <appId>` | Start an app (Spotify is `CC32E753`). Takes over the screen.           |

Ask the user before `volume` or `launch`. Before changing a volume, read it; afterwards, put it
back and say what moved.

## On the device

- `cast status` prints the link state, level and mute; `cast up` and `cast down` step one detent.
- `volume_ip`, `tv_ip` and `tv_name` are read at boot: `reboot` after changing them.
- `spotify tv` runs the whole Play on TV sequence and reports progress on the device chip.

## How receivers behave

- A receiver that is switched off leaves the network entirely, so failed connections are normal.
  `CastVolume` backs off from 2 s to 60 s and retries at once when the knob turns or playback
  moves to the TV. Detents turned while the link is down are dropped, never replayed.
- Receivers drop a link that does not answer their PING, and `CastClient` drops one that goes
  quiet for 20 s or leaves a request unanswered for 3 s.
- `stepInterval` in the status is the smallest level step worth sending. One detent moves the
  level by that step, or by 0.02 if the receiver reports less.
- A receiver may not report volume changes made with its own remote. The level the knob holds is
  then stale and the next detent can jump; check with `hold` while pressing the remote.
- A TV's own Cast volume does not reach a soundbar on HDMI ARC. Point `volume_ip` at the device
  that makes the sound.
- Receivers present self-signed certificates, so the firmware depends on
  `CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY`.
