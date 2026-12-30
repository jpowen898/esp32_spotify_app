# Console reference

The knob has a serial console on its USB-C port (the ESP32-S3 USB-JTAG serial port, usually
`/dev/ttyACM0` on Linux). Open it with the ESP-IDF monitor, or run single commands from a PC with
`tools/console.py`. For everyday use of the knob see the [user guide](user-guide.md).

This application has an integrated device console with several helpful debugging commands implemented.

- Help

```
heap
  Show heap information

help  [<string>] [-v <0|1>]
  Print the summary of all registered commands if no arguments are given,
  otherwise print summary of given command.
      <string>  Name of command
  -v, --verbose=<0|1>  If specified, list console commands with given verbose level

light_sleep  <type>
  Config light sleep mode
        <type>  light sleep mode: enable

param  <action> [<name>] [<value>]
  param command: 'list', 'read', 'save', 'erase', 'default', or 'set <name>
  <value>'
      <action>  'list', 'read', 'save', 'erase', 'default', or 'set'
        <name>  Parameter name (used with 'set')
       <value>  Parameter value (used with 'set')

ping  <host>
  send ICMP ECHO_REQUEST to network hosts
        <host>  Host address

reboot
  Reboots the ESP32

spotify  <action>
  spotify command: 'status', 'play', 'pause', 'next', 'previous', 'shuffle',
  'update', 'refreshToken', 'repeat'
      <action>  Spotify action: 'play', 'pause', 'next', 'previous', 'status', 'shuffle', 'repeat'

sta_connect  <ssid> [<pass>] [-n <channel>]
  WiFi is station mode, join specified soft-AP
        <ssid>  SSID of AP
        <pass>  password of AP
  -n, --channel=<channel>  channel of AP

top
  Show task information

wifi  <action> [<bssid>]
  Show the access point in use and the others of the network, or roam
      <action>  'status'; 'nodes', the access points of the network seen by the last scan; 'scan' for
                every network; 'roam' to check now; 'join <bssid>' to move to one access point
      <bssid>  access point for 'join'
```

- Reboot `reboot`. Does a system reset on the ESP32

- Task stats `top`

```
spotify> top
+----------------------+---------+----------+-------------+----------+-----------+
| Task Name            | Util(%) | Total(%) | HighWater   | Priority | State     |
+----------------------+---------+----------+-------------+----------+-----------+
| IDLE0                |   90.8% |    90.2% |         628 |        0 | Ready     |
| IDLE1                |   78.0% |    81.3% |         636 |        0 | Ready     |
| spotifyTask          |   21.8% |    19.6% |        6092 |        5 | Blocked   |
| LVGL                 |    3.6% |     3.7% |        5336 |        2 | Blocked   |
| wifi                 |    1.7% |     1.6% |        3344 |       23 | Blocked   |
| esp_timer            |    1.6% |     1.6% |        2960 |       22 | Suspended |
| tiT                  |    1.1% |     1.0% |        1816 |       18 | Blocked   |
| ui_update_task       |    0.8% |     0.8% |        6304 |        5 | Blocked   |
| console_repl         |    0.5% |     0.0% |        5936 |        2 | Running   |
| sys_evt              |    0.1% |     0.1% |         432 |       20 | Blocked   |
| ipc1                 |    0.0% |     0.0% |         536 |       24 | Suspended |
| main                 |    0.0% |     0.0% |        5580 |        1 | Suspended |
| ipc0                 |    0.0% |     0.0% |         528 |       24 | Suspended |
| user_encoder_lo      |    0.0% |     0.0% |        7488 |        2 | Blocked   |
| Tmr Svc              |    0.0% |     0.0% |        1364 |        1 | Blocked   |
+----------------------+---------+----------+-------------+----------+-----------+
```

- Heap tracing

```
spotify> heap
I (8604) HeapInfo: Free heap: 36256 bytes
I (8605) HeapInfo: Minimum free heap since boot: 17292 bytes
I (8606) HeapInfo: Largest free block: 22528 bytes
```

- ping

```
spotify> ping 192.168.1.80
I (340988) WIFI: Pinging Peer with IPv6 addr 192.168.1.80
I (341038) WIFI: 64 bytes from 192.168.1.80 icmp_seq=1 ttl=63 time=47 ms
I (342259) WIFI: 64 bytes from 192.168.1.80 icmp_seq=2 ttl=63 time=267 ms
I (343487) WIFI: 64 bytes from 192.168.1.80 icmp_seq=3 ttl=63 time=497 ms
I (344197) WIFI: 64 bytes from 192.168.1.80 icmp_seq=4 ttl=63 time=206 ms
I (345111) WIFI: 64 bytes from 192.168.1.80 icmp_seq=5 ttl=63 time=120 ms
I (345990) WIFI:
--- 192.168.1.80 ping statistics ---
I (345990) WIFI: 5 packets transmitted, 5 received, 0% packet loss, time 1137ms
```

- Battery `battery`: raw ADC reading, pin and rail voltage, estimated charge and power source
- Buzz `buzz 1` (knob step) or `buzz 2` (volume not supported) on the vibration motor
- sta_connect
- light_sleep
- Wi-Fi access points and roaming
  - Access point in use, its signal and the roaming state `wifi status`
  - Access points of the network found by the last scan, `*` marking the one in use, `wifi nodes`
  - Scan for every network, as the Wi-Fi screen does, `wifi scan`
  - Check the signal now and move to a clearly stronger access point `wifi roam`. Each decision is logged in one line starting with `roam:`.
  - Move to one access point `wifi join <bssid>`, for testing. If it cannot be joined after three attempts the knob goes back to the strongest
    one.
- Spotify
  ```
  Spotify command usage:
    spotify <action> [<device>]
      action: 'play', 'pause', 'next', 'previous', 'status', 'shuffle', 'update', 'getQueue', 'refreshToken', 'userInfo', 'getPlaylists', 'repeat', 'devices', 'tv', 'transfer'
      device: device name or ID for 'transfer'
  ```
  - Each `spotify` sub command that is run will put the Spotify client into verbose mode for the duration of the test command. This will make the ESP32
    display the raw json responses from the Spotify Web API to the console and can be useful for debugging.
  - Status `spotify status`
  - Play song `spotify play`
  - Pause song `spotify pause`
  - Next song `spotify next`
  - Previous song `spotify previous`
  - Shuffle current playlist `spotify shuffle`
  - Repeat `spotify repeat`
  - Update current song and player status `spotify update`
  - Refresh Token `spotify refreshToken`
  - List Spotify Connect devices `spotify devices`
  - Start playing on the TV `spotify tv`
  - Move playback to a device `spotify transfer "<device name or ID>"`
  - List the linked accounts `spotify users`
  - Reload the playlists `spotify getPlaylists`, and list them as the Playlists screen orders them `spotify playlists`
  - Open playlist row `n` as if it were tapped `spotify openPlaylist <n>`, load its next page of songs `spotify moreSongs`, or scroll its song
    list by `n` rows as the knob would `spotify scrollSongs <n>` (scroll up with `spotify scrollSongs -- -<n>`). `spotify songs` lists the loaded songs
    and the thumbnail cache. An open playlist loads at most its first 5000 songs.
  - Press the playlist screen's Play or Shuffle button `spotify playPlaylist`, `spotify shufflePlaylist`, or tap song row `n` of the open
    playlist `spotify playSong <n>`. Songs play in their playlist, by position; Recently Played, which has no playlist, plays as a list of
    tracks.
  - Play a context, optionally from a track `spotify playIn <context URI>[,<track URI>]`
  - Print the raw reply of any Web API GET `spotify get "<path>"`, e.g. `spotify get "me/playlists?limit=1"`
  - Switch to an account `spotify user <number>`, forget one `spotify removeUser <number>`
  - Start or stop serving the account link page `spotify link`, `spotify linkStop`
  - Turn on or off showing the next queued song the moment a song ends `spotify guess` (on at boot). The knob then asks Spotify a second
    later and corrects the screen if something else plays. `track` log lines show each change and how long Spotify took to confirm it.
  - Add a song to the queue `spotify queue spotify:track:<id>`. The queue is read again at the next poll, once for a run of additions.
  - Start the Spotify AI DJ `spotify dj`. While the DJ talks between songs the knob shows "Spotify DJ" and, with the `dj_mute` param on (the
    default), turns the knob volume to 0 and puts it back when the next song starts, unless the knob was turned in between. `spotify djMute`
    turns the mute off or on and saves the choice. The knob recognises the DJ talking from Spotify reporting the DJ playlist as the context
    with no item, so the mute starts within about two seconds of the voice and ends within about one second of the song.
- Cast volume `cast status`, `cast up`, `cast down`. Shows the state of the connection to the `volume_ip` receiver, or steps its volume by one knob detent.
- Param Console Command
  - List all parameters `param list`

  ```
  spotify> param list
  **************************** Params ***************************
  wifi_ssid = K2
  wifi_password = **************
  client_id = 9ffbd5c2fd4dgf2fdsasdf91dced28c9
  client_secret = ********************************
  user1_name = Parker
  user1_token = **************************************************
  user1_refresh = **************************************************
  ***************************************************************
  ```
  - Set a parameter `spotify> param set <param_name> <value>`

  ```
  spotify> param set wifi_ssid MyWiFi
  spotify> param set wifi_password MySecretPass
  ```

  - Save Parameters `spotify> param save <param_name>`. This command indicates that the named param should be updated in memory. If no param name is given it will save all params to memory.

  - Erase Parameters `spotify> param erase <param_name>`. This command indicates that the named param should be erased from memory. If no param name is given it will erase all params to memory.

## Example console session

```
I (566) pp: pp rom version: e7ae62f
I (567) net80211: net80211 rom version: e7ae62f
I (569) wifi:wifi driver task: 3fcb71f4, prio:23, stack:6656, core=0
I (580) wifi:wifi firmware version: 14da9b7
I (581) wifi:wifi certification version: v7.0
I (581) wifi:config NVS flash: enabled
I (581) wifi:config nano formatting: disabled
I (581) wifi:Init data frame dynamic rx buffer num: 32
I (581) wifi:Init static rx mgmt buffer num: 5
I (582) wifi:Init management short buffer num: 32
I (582) wifi:Init static tx buffer num: 16
I (582) wifi:Init static tx FG buffer num: 2
I (582) wifi:Init static rx buffer size: 1600
I (583) wifi:Init static rx buffer num: 10
I (583) wifi:Init dynamic rx buffer num: 32
I (584) wifi_init: rx ba win: 6
I (584) wifi_init: accept mbox: 6
I (584) wifi_init: tcpip mbox: 32
I (584) wifi_init: udp mbox: 6
I (585) wifi_init: tcp mbox: 6
I (585) wifi_init: tcp tx win: 5744
I (585) wifi_init: tcp rx win: 5744
I (585) wifi_init: tcp mss: 1440
I (585) wifi_init: WiFi IRAM OP enabled
I (585) wifi_init: WiFi RX IRAM OP enabled
I (586) phy_init: phy_version 701,f4f1da3a,Mar  3 2025,15:50:10

I (624) wifi:mode : sta (fc:01:2c:d1:ef:9c)
I (625) wifi:enable tsf
I (625) WIFI: WiFi event: 0x2b
I (626) wifi:Set ps type: 1, coexist: 0

I (627) WIFI: WiFi event: 0x2
I (627) WIFI: initialize_wifi DONE.
I (629) WIFI: Connecting to K2...
I (645) WIFI: WIFI_CONNECT_START, ret: 0x0
I (646) main: Starting Spotify App

I (648) display_init: Initialize SPI bus
I (649) display_init: Install panel IO
I (651) display_init: Install SH8601 panel driver
I (652) sh8601: LCD panel create success, version: 1.0.0
spotify> W (940) sh8601: The 36h command has been used and will be overwritten by external initialization sequence
I (942) display_init: Register display driver to LVGL
I (947) display_init: Install LVGL tick timer
I (948) display_init: Starting LVGL task
I (1065) Knob: Iot Knob Config Succeed, encoder A:8, encoder B:7
W (1066) wifi:Haven't to connect to a suitable AP now!
**************************** Params ***************************
wifi_ssid = K2
wifi_password = **************
client_id = 9aebd5c245f3425e82263b91dced28c9
client_secret = ********************************
user1_name = Parker
user1_token = **************************************************
user1_refresh = **************************************************
***************************************************************
W (1072) wifi:Haven't to connect to a suitable AP now!
W (2066) wifi:Haven't to connect to a suitable AP now!
W (2072) wifi:Haven't to connect to a suitable AP now!
I (3129) wifi:new:<6,0>, old:<1,0>, ap:<255,255>, sta:<6,0>, prof:1, snd_ch_cfg:0x0
I (3131) wifi:state: init -> auth (0xb0)
I (3134) WIFI: WiFi event: 0x2b
I (3136) wifi:state: auth -> assoc (0x0)
I (3148) wifi:state: assoc -> run (0x10)
I (3167) wifi:connected with K2, aid = 19, channel 6, BW20, bssid = 0e:ea:14:2b:38:da
I (3169) wifi:security: WPA2-PSK, phy: bgn, rssi: -54
I (3173) wifi:pm start, type: 1

I (3173) wifi:dp: 1, bi: 102400, li: 3, scale listen interval from 307200 us to 307200 us
I (3175) wifi:set rx beacon pti, rx_bcn_pti: 0, bcn_timeout: 25000, mt_pti: 0, mt_time: 10000
I (3177) WIFI: WiFi event: 0x4
I (3178) WIFI: WIFI_EVENT_STA_CONNECTED
I (3180) wifi:AP's beacon interval = 102400 us, DTIM period = 1
I (3195) wifi:<ba-add>idx:0 (ifx:0, 0e:ea:14:2b:38:da), tid:6, ssn:1, winSize:64
I (3201) wifi:<ba-add>idx:1 (ifx:0, 0e:ea:14:2b:38:da), tid:0, ssn:0, winSize:64
I (4199) esp_netif_handlers: sta ip: 192.168.2.23, mask: 255.255.255.0, gw: 192.168.2.1
I (4201) WIFI: STA_GOT_IP:192.168.2.23
spotify>
```
