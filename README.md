# 🎵 ESP32 Spotify App

A Spotify remote control for the [WaveShare ESP32-S3 Knob](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8),
a 1.8" round touch screen inside a rotary knob. It controls playback on your phone, speakers, TV or
computer through the [Spotify Web API](https://developer.spotify.com/documentation/web-api): the
music keeps playing where it is, and the knob is the dial on your desk or coffee table.

![The knob showing the Now Playing screen](example.jpg)

![Now Playing, volume, a playlist and the device list](docs/images/screens.png)

## Features

- **Now Playing**: album art, play, pause, skip, seek on the ring at the screen edge, shuffle
  (Smart Shuffle is shown), and the queue.
- **Volume on the knob**: turn the ring, feel a tick for each step, or drag the on-screen ring.
- **Playlists**: Liked Songs, Recently Played and your playlists, most recently used first, with
  album thumbnails. Play a playlist, a single song in it, or add songs to the queue.
- **Devices**: move the music to any Spotify Connect device.
- **Play on TV**: one tap starts Spotify on a Google Cast TV, waking it if it is off.
- **Cast speaker volume**: while the TV plays, the knob steps the volume of a Cast speaker, such as
  a soundbar, over a connection that stays open, so it follows the knob without lag.
- **Several accounts**: up to four Spotify accounts, linked by scanning a QR code with a phone.
- **Wi-Fi on the screen**: pick a network and type its password on the knob. On a mesh network the
  knob keeps to a strong access point.
- **Spotify AI DJ**: shows when the DJ is talking and can mute its voice.
- **Battery**: runs from its battery or USB-C, with a battery icon on every screen.

The [user guide](docs/user-guide.md) shows each screen and how to use it.

## What you need

- A [WaveShare ESP32-S3-Knob-Touch-LCD-1.8](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8).
- A Spotify Premium account. The Web API only controls playback for Premium accounts.
- A free Spotify developer account with a Spotify app of your own. The firmware comes with no
  Spotify credentials: every knob signs in through an app its owner registers. See
  [Create your Spotify app](#create-your-spotify-app).
- A 2.4 GHz Wi-Fi network.
- [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/index.html)
  5.5.x to build the firmware.

## Getting started

### Build and flash

1. Connect the knob to your computer with USB-C. The knob has two ESP32 chips, and the orientation
   of the USB-C plug selects which one is connected. This project runs on the ESP32-S3: with the
   plug the right way up, a serial port named `Espressif USB JTAG/serial debug unit` appears
   (usually `/dev/ttyACM0` on Linux). If it does not, turn the plug over.
2. Build and flash from a terminal:

   ```bash
   . ~/.espressif/tools/activate_idf_v5.5.4.sh   # or however you load ESP-IDF 5.5.x
   idf.py build
   idf.py -p /dev/ttyACM0 flash monitor
   ```

   Or in VS Code, install the
   [ESP-IDF extension](https://www.waveshare.com/wiki/Install_Espressif_IDF_Plugin_Tutorial), open
   this project and choose `ESP-IDF: Build, Flash and Monitor` (`ctrl+E, D`).

### Join Wi-Fi

On the knob, open `Settings`, then `Wi-Fi`, tap your network and type its password.

The same can be done from the console (the monitor window, `ctrl+E, M` in VS Code):

```
param set wifi_ssid <your_wifi_ssid>
param set wifi_password <your_wifi_password>
reboot
```

When the connection works, the log shows `WIFI_EVENT_STA_CONNECTED` and then `STA_GOT_IP` with the
address the knob was given.

### Create your Spotify app

The knob talks to Spotify as an app that you register yourself, under your own Spotify developer
account. There is no shared app to use instead: Spotify only lets approved businesses offer one
app to everyone. Registering is free and takes a few minutes.

Spotify sends a phone back to an HTTPS address after it approves an account, so the phone comes
back by way of a small static page, [`docs/link.html`](docs/link.html), which passes the result on
to the knob. The app needs that page's address, so host the page first:

1. Host `docs/link.html` on any HTTPS site. GitHub Pages of your fork works and is free: serve the
   `docs/` folder, and the page is at `https://<user>.github.io/<repo>/link.html`.
2. Sign in to the [Spotify developer dashboard](https://developer.spotify.com/dashboard) with your
   Spotify account and accept the developer terms. That makes it a developer account.
3. Choose `Create app`. Give it any name and description, enter the address from step 1 as its
   Redirect URI, and tick `Web API`.
4. Open the app's settings and note its client ID and client secret. Keep the secret private.

### Link a Spotify account

1. Store the app's credentials and the page's address on the knob from the console, then reboot:

   ```
   param set client_id <your_client_id>
   param set client_secret <your_client_secret>
   param set auth_redirect https://<user>.github.io/<repo>/link.html
   reboot
   ```

2. On the knob, open `Settings`, `Accounts`, `Add account`, and scan the QR code with a phone on
   the same Wi-Fi. Approve the knob on Spotify's page and the knob switches to that account.

### Link someone else's account

A Spotify app you register stays in development mode, which only serves the accounts on its user
list. The account that owns the app is always on it. Before anyone else, a housemate for example,
can link their account:

1. In the dashboard, open your app and go to `User Management`.
2. Add their name and the email address of their Spotify account. Spotify limits how many
   accounts an app in development mode may list.
3. Have them scan the knob's QR code.

An account that is not on the list gets through Spotify's sign-in page, and then the knob says
"This account is not on your Spotify app's user list". Spotify lifts the list only for apps of
approved businesses; see its
[quota modes](https://developer.spotify.com/documentation/web-api/concepts/quota-modes).

## Settings

Settings are stored on the knob and read when it starts. Change one from the console with
`param set <name> <value>`, then `reboot`. `param list` shows them all; secrets print as asterisks.

| Setting                      | Meaning                                                                                  |
| ---------------------------- | ---------------------------------------------------------------------------------------- |
| `wifi_ssid`, `wifi_password` | Wi-Fi network. Also set from the Wi-Fi screen.                                           |
| `client_id`, `client_secret` | Credentials of your Spotify app.                                                         |
| `auth_redirect`              | HTTPS address of the hosted `docs/link.html`, as registered with Spotify.                |
| `tv_name`                    | The TV's name in Spotify, for example `"Living Room TV"`. Empty uses the first TV found. |
| `tv_ip`                      | The TV's IP address, used to wake it and open its Spotify app.                           |
| `volume_ip`                  | IP address of the Cast speaker whose volume the knob steps while the TV plays.           |
| `volume_buzz`                | Tick the vibration motor on each knob detent. On by default; `0` turns it off.           |
| `dj_mute`                    | Turn the volume to 0 while the Spotify AI DJ talks. On by default.                       |
| `roam_rssi`                  | Signal in dBm below which the knob looks for a stronger access point. Default -70.       |
| `active_user`, `userN_*`     | The linked accounts and the one in use. Managed from the Accounts screen.                |

A negative value needs `--` before the name: `param set -- roam_rssi -75`.

## Documentation

- [User guide](docs/user-guide.md): every screen and how to use it, with troubleshooting.
- [Console reference](docs/console.md): the serial console commands, for setup and debugging.
- [AGENTS.md](AGENTS.md): how the code is organised, for contributors and AI coding agents.
- [Video short](docs/video-short.md): script and shot list for a short demo video.

## Technical notes

### Security

- No TLS server certificate is verified, for the Spotify API or for Cast receivers (which use
  self-signed device certificates).
- While the Add account screen is open the knob serves plain HTTP on port 80, and anyone on the
  network can link a Spotify account to it.
- Spotify tokens and the Wi-Fi password are stored on the knob's flash unencrypted.

### Battery and buzz

A small icon at the top of the screen shows the battery level, red below 10%. On USB it shows a charging symbol instead: the board measures
its supply rail (GPIO 1, through a 10k/10k divider), which on USB is the USB supply, so the cell level cannot be read and the board does not
report whether the cell is charging. USB arrives through a diode at about 4.33 V, only a little above a full cell, so when the reading is in
doubt the icon shows a full battery rather than the charging symbol. The level is sampled every 10 seconds, smoothed, and estimated from a typical Li-ion voltage curve.

The knob's buzz comes from its vibration motor (a DRV2605 driver on the touch I2C bus). Each detent of the knob ticks, on every
screen, and a volume step on a device without volume control buzzes. `param set volume_buzz 0` and a `reboot` turn it off. The motor runs with
the driver chip's default strength and no calibration, so it may need tuning.

### Mesh networks and roaming

A mesh network has several access points with one name. The knob joins the strongest one and keeps to a strong one by itself:

- If the strongest access point refuses the first association, as a mesh node can after the knob was reset without leaving it, the knob tries
  it twice more before falling back to a weaker one.
- When the signal is weaker than the `roam_rssi` param (default -70 dBm), shortly after joining or later, the knob scans for the network's
  other access points. If one is at least 10 dB stronger it moves to that one, which interrupts the network for about 4 seconds. Spotify
  requests and the Cast volume link reconnect by themselves.
- While the signal stays weak the checks back off from 30 seconds to 15 minutes, so the knob does not scan all the time, and a further
  5 dB drop starts a check at once. The 10 dB margin keeps it from moving back and forth between two access points.

If the network cannot be joined at all, for example while the router restarts, the knob tries again every minute. A password just typed on
the screen is reported as wrong after two retries, and stays shown between those minute retries. A guard also checks every 30 seconds: if
the knob is offline and nothing has happened for 90 seconds, it joins the network again and logs `Guard: offline with nothing in progress`.

This works without 802.11k/v support in the network. Set `roam_rssi` with `param set -- roam_rssi -75` (the `--` lets the value start with
`-`), then `reboot`. The `wifi` console command shows what the knob sees and starts a check by hand.

## Development

### SquareLine Studio UI project

The UI files were generated by the squareline studio's project in `sq_studio_prj/`. To modify these files install the latest version of squareline studio and then open the project. After making any changes to the UI select `Export -> Export UI Files`. This will automatically generate the files LVGL files and put them in `components/ui/generated/`. Then simply build the project and flash the device again to get the update UI on the device.

The device chip, the Devices screen, the `Play on TV` button, the Wi-Fi and Accounts settings and the rows of the playlist and song lists are not
part of the Squareline project. They are written by hand in `components/ui/ui_devices.c`, `ui_wifi.c`, `ui_accounts.c` and `ui_playlists.c` and
attach to the generated screens at startup. `tools/ui_snapshot.sh` renders all screens on a PC so layout changes can
be checked without flashing.

Note: there are some dynamic UI elements which, if updated, need to be manually copied into the correct location in the code. Specifically these elements are the
list rows which display the individual songs in the queue. If these are modified then some of the generated code will need to be coppied into the class
constructor in `components/spotify/SpotifyQueueItem.cpp`.

### Host tools

- `tools/ui_snapshot.sh` renders every screen state on a PC to PNGs. The pictures in the user guide
  come from it.
- `tools/console.py` runs console commands on the knob and prints the replies.
- `tools/cast_host_test.sh` runs the Cast client on a PC against a real receiver.
- `tools/make_shuffle_icons.py` draws the Shuffle button's on and Smart Shuffle icons.
