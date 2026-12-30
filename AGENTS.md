# AGENTS.md

Guidance for AI coding agents working in this repository. `CLAUDE.md` imports this file, so it is
the single source of instructions for both OpenAI Codex and Claude Code.

## Project shape

ESP-IDF firmware for the WaveShare ESP32-S3 Knob (1.8" round 360x360 touch LCD with a rotary
encoder ring) that remote-controls Spotify through the Spotify Web API.

- `main/main.cpp`: startup, the UI update task, the encoder task, and the wiring between UI
  callbacks and `Spotify`.
- `components/spotify`: the `Spotify` singleton. One task drains an action queue and makes every
  blocking Web API call; `SpotifyClient` and `HttpClient` do HTTPS and token refresh. Each
  `HttpClient` keeps one connection open between requests to the same host.
  `SpotifyClient` also holds the linked accounts (four param slots, one active), and
  `SpotifyLinkServer` is the web server a phone visits to link another one. `SpotifyThumbnails`
  downloads and caches the album thumbnails of the song rows of an open playlist.
- `components/cast`: Google Cast v2 sender. `CastClient` is the protocol with no ESP dependencies,
  `CastTlsTransport` is its esp-tls socket, `CastVolume` is the task that steps the volume of the
  receiver named by the `volume_ip` param.
- `components/ui`: display and LVGL bring-up, SquareLine-generated screens in `generated/`, and
  hand-written screens: `ui_devices.c`, `ui_wifi.c` and `ui_accounts.c`, built on `ui_list.c`.
  `ui_playlists.c` fills the generated Playlists and PlayList screens with rows; the song list
  keeps only the rows on screen and rebinds them to other songs as it scrolls.
  `ui_volume.c` turns the Now Playing arc into a volume slider while the volume overlay is shown.
  `ui_now_playing.c` keeps the Now Playing screen readable over album art, makes its Wi-Fi icon
  open the Wi-Fi screen, and lets only touches on the ring reach the seek arc.
  `ui_battery.c` is the battery icon on LVGL's top layer, above every screen, and `ui_notice.c`
  is a short error message there that a tap closes.
- `components/battery`: reads the supply rail on GPIO 1 (BATT_ADC) with the ADC one-shot driver.
  On USB the rail reads above a full cell, so the cell level is unknown; no charger status pin
  reaches the ESP32-S3.
- `components/haptic`: the "buzz". The board has no buzzer; it has an LRA vibration motor on a
  DRV2605 (I2C 0x5A, on the touch bus), played with ROM library effects.
  The DRV2605 only finishes an effect while GPIO 38, the UART line to the board's ESP32
  co-processor, is high; `haptic_init()` drives it, and left floating it hangs the chip.
- `components/param`: NVS-backed `params::Param<T>` settings.
- `components/console_commands`, `components/wifi`: serial console commands, and the Wi-Fi
  station with the scan and connect calls behind the Wi-Fi settings screen. `roam.cpp` keeps the
  station on a strong access point of a mesh network and holds the `wifi` console command.
- `tools/`: host-side helpers. `sq_studio_prj/`: the SquareLine Studio project.
- `docs/link.html`: static page, hosted on HTTPS, that Spotify redirects a phone to while an
  account is being linked. It sends the phone on to the knob.
- `docs/user-guide.md`, `docs/console.md`: how to use the knob and its console. The pictures in
  `docs/images/` are `tools/ui_snapshot.sh` renders; refresh them when a screen changes.

## Build

Target `esp32s3`, ESP-IDF 5.5.x. On a machine set up with the Espressif Installation Manager:

```bash
. ~/.espressif/tools/activate_idf_v5.5.4.sh   # use the installed 5.5.x version
idf.py build
```

- The `.devcontainer` image is an unpinned `espressif/idf:latest`; check `idf.py --version` inside
  it before trusting a build.
- Building with a different IDF patch release than the one that wrote `sdkconfig` rewrites the
  file. Commit only intended option changes, not that churn (`git checkout sdkconfig` drops it).
- C++ exceptions and RTTI are off, so nlohmann-json aborts on a type mismatch. Check types
  (`find()`, `is_string()`, `is_number()`) before converting any value that came from the network.

## Device

- Ask the user before flashing, erasing flash or changing the partition table, unless they have
  already said to flash this device in the current task. Never burn efuses.
- The console is the ESP32-S3 USB-JTAG serial port (`/dev/serial/by-id/usb-Espressif_USB_JTAG*`,
  usually `/dev/ttyACM0`). `tools/console.py` runs console commands and prints the replies.
  With no USB host a console read fails at once, so `ConsoleCommands.cpp` makes the console task
  sleep between tries; without that it starves the start-up task and the knob never boots on battery.
- Settings are NVS params read at boot: `param list`, `param set <name> <value>`, then `reboot`.
  Secret params print as asterisks. Never read or ask for their values, and let the user enter
  passwords and tokens themselves.

| Param                                                    | Meaning                                                                  |
| -------------------------------------------------------- | ------------------------------------------------------------------------ |
| `wifi_ssid`, `wifi_password`                             | Wi-Fi network                                                            |
| `client_id`, `client_secret`                             | Spotify app credentials                                                  |
| `userN_name`, `userN_id`, `userN_token`, `userN_refresh` | Linked Spotify accounts, N = 1 to 4                                      |
| `active_user`                                            | Account in use, counted from 0                                           |
| `auth_redirect`                                          | HTTPS address of the hosted `docs/link.html`, as registered with Spotify |
| `tv_name`                                                | Spotify device name of the TV; empty picks the first TV                  |
| `tv_ip`                                                  | TV Cast address, used to wake it and open its Spotify app                |
| `volume_ip`                                              | Cast receiver whose volume the knob steps while the TV plays             |
| `roam_rssi`                                              | Signal in dBm below which the knob looks for a stronger access point     |
| `volume_buzz`                                            | Buzz the vibration motor on each knob detent; on by default              |
| `dj_mute`                                                | Turn the knob volume to 0 while the Spotify AI DJ talks between tracks   |

A negative value needs `--` before the name: `param set -- roam_rssi -75`.

## UI

- `components/ui/generated/` is exported from SquareLine Studio and overwritten on every export.
  Do not edit it. Add widgets and screens in hand-written files (see `ui_devices.c`) that attach
  to the generated screens after `ui_init()`. `ui_list.h` has the list screen, back button and
  Settings entry they share.
- Hand-written screens are fed by polling: `ui_poll_timer_cb` in `main.cpp` is an LVGL timer that
  redraws them when a change counter (`espwifi_change_count()`, `accountsChangeCount()`) moves.
- LVGL 8.4 is configured through Kconfig; there is no `lv_conf.h`.
- LVGL calls from outside the LVGL task need `ui_lvgl_lock()` / `ui_lvgl_unlock()`. The mutex is
  not recursive and event callbacks already hold it, so callbacks must not lock or block: they
  queue a `Spotify` action instead.

## Verifying changes

1. `idf.py build`.
2. UI changes: `tools/ui_snapshot.sh` renders every screen state on the host to PNGs; look at them.
3. Cast changes: `tools/cast_host_test.sh <ip> status` runs `CastClient` on the host against a
   real receiver.
4. Behaviour on the device needs a flash and `tools/console.py`.

Say what was verified and what was not. Format changed C and C++ files with `clang-format -i`
(not `components/ui/generated/`) and changed markdown with `prettier`.

## Cautions

- Cast commands act on real devices in someone's home. Reading status is free; ask before
  changing a volume or launching an app, and put back what you change.
- `CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY=y`: no TLS server certificate is verified, for Cast
  receivers (which use self-signed device certificates) and for the Spotify API alike.
- Keep credentials, tokens and home network details out of commits, logs and docs.
- While the Add account screen is open the knob serves plain HTTP on port 80, and anyone on the
  network can link a Spotify account to it.
- Internal RAM is the scarce resource: task stacks, FreeRTOS objects and DMA buffers cannot live
  in PSRAM, and small allocations fill the rest of it by design. Those that cannot move draw on
  the pool that `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL` sets aside. After adding a task or a
  screen, run `heap regions` on the device with Wi-Fi up, music playing and the Add account
  screen open: the region of that size must keep a `min_free` of 15 KB or more. A larger reserve adds no
  headroom, because what it displaces lands in the pool; lower the demand instead (a task stack, a
  buffer).

## Skills

Repository skills live in `.agents/skills/<name>/SKILL.md`. Codex discovers them there and Claude
Code reads them through the `.claude/skills` symlink.

- `flash-and-test-knob`: build, flash and exercise the firmware over the serial console.
- `preview-ui`: render the screens on the host and add hand-written LVGL screens.
- `debug-cast`: probe Cast receivers from the host and debug the knob's Cast links.
