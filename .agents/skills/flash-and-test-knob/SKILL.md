---
name: flash-and-test-knob
description: Build the firmware, flash it to the attached WaveShare knob and exercise it over the serial console. Use when a change needs checking on the real device, when setting device params, or when reading device logs.
---

# Flash and test the knob

## Build

```bash
. ~/.espressif/tools/activate_idf_v5.5.4.sh   # use the installed 5.5.x version
idf.py build
```

If `git status` lists `sdkconfig` afterwards and no option change was intended, drop the rewrite
with `git checkout sdkconfig`.

## Flash

Ask the user first unless they already said to flash this device in the current task. Flashing
replaces whatever build is on the knob, which may be one that was never pushed; NVS params survive.

```bash
idf.py -p /dev/ttyACM0 flash
```

- To keep the build that is being replaced, read it back first:
  `esptool.py -p /dev/ttyACM0 read_flash 0x10000 0x300000 backup/<name>.bin` (`backup/` is
  git-ignored), and restore it with `write_flash 0x10000`.
- Do not erase flash, change `partitions.csv`, or touch efuses.
- The console must stay on USB-JTAG serial (`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG`). A build with
  the console on USB-OTG CDC reboots the chip whenever a serial port closes and makes the knob
  re-enumerate under another name. If the port goes silent after such a flash (`lsusb` shows
  `303a:0009` instead of `303a:1001`), the knob needs its reset button pressed or a power cycle.

## Console

`tools/console.py` sends one console command per argument and prints the device output for
`--wait` seconds after each. With no command it only listens.

```bash
tools/console.py heap top
tools/console.py --wait 12 reboot            # boot log
tools/console.py --wait 8 "spotify devices"
tools/console.py --wait 30                   # watch the log
```

| Command                                        | Use                                                        |
| ---------------------------------------------- | ---------------------------------------------------------- |
| `param list`, `param set <name> <value>`       | Settings; `reboot` afterwards, they are read at boot       |
| `spotify status\|play\|pause\|next\|previous`  | Playback                                                   |
| `spotify devices`                              | List Spotify Connect devices (`*` marks the active one)    |
| `spotify tv`                                   | Start playing on the TV, waking it if needed               |
| `spotify transfer "<name or id>"`              | Move playback to a device                                  |
| `spotify users`                                | List the linked accounts (`*` marks the active one)        |
| `spotify user <n>`, `spotify removeUser <n>`   | Switch to an account; forget one                           |
| `spotify link`, `spotify linkStop`             | Serve the account link page (prints its address); stop     |
| `cast status\|up\|down`                        | Cast volume link state; step one detent                    |
| `heap`, `top`, `ping <host>`                   | Memory, tasks, network                                     |
| `heap regions`                                 | Memory, with each internal heap region listed              |
| `wifi status\|nodes\|scan\|roam`               | Access point in use, others of the network, roam now       |
| `wifi join <bssid>`                            | Move to one access point, to test roaming                  |
| `battery`                                      | Battery reading, charge and power source                   |
| `buzz 1\|2`                                    | Vibration motor buzz; it can be heard, mind sleepers       |
| `spotify getPlaylists`, `spotify playlists`    | Reload the playlist list; print it in screen order         |
| `spotify openPlaylist <n>`                     | Open playlist row n as if tapped                           |
| `spotify scrollSongs <n>`, `spotify moreSongs` | Scroll the song list n rows (`-- -<n>` up); load next page |
| `spotify songs`                                | Loaded songs and the thumbnail cache                       |
| `spotify playPlaylist`, `shufflePlaylist`      | Press the open playlist's Play or Shuffle button           |
| `spotify playSong <n>`                         | Tap song row n of the open playlist                        |
| `spotify playIn <context>[,<track>]`           | Play a context URI, from a track URI                       |
| `spotify get "<path>"`                         | Raw reply of a Web API GET                                 |

`spotify <action>` runs the action with verbose logging, which prints the raw Web API JSON.

## After a flash

- The boot log reaches `STA_GOT_IP` with no `abort()`, `Guru Meditation` or reboot loop.
- The `rssi:` line of the boot log, or `wifi status`, shows the signal of the access point joined.
  On a mesh network the knob moves off a weak one by itself within a minute; roaming decisions are
  logged as `roam:`.
- `heap regions` lists the internal heap regions. The one as large as
  `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL` is the pool for allocations that cannot use PSRAM: watch
  its `min_free` after exercising network features. The other regions run full by design.
- Wi-Fi credentials, Spotify tokens and other secrets are the user's to enter. Set only
  non-secret params yourself.
- Say which behaviours were exercised on the device and which were not.
