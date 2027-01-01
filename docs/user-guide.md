# User guide

How to use the Spotify knob once it is set up. For building, flashing and the one-time Spotify
setup, see the [README](../README.md).

- [The knob](#the-knob)
- [Main menu](#main-menu)
- [Now Playing](#now-playing)
- [Volume](#volume)
- [Playlists and songs](#playlists-and-songs)
- [Queue](#queue)
- [Devices and Play on TV](#devices-and-play-on-tv)
- [Spotify DJ](#spotify-dj)
- [Settings](#settings)
- [Battery and buzz](#battery-and-buzz)
- [Troubleshooting](#troubleshooting)

## The knob

- **Ring**: turn it to change the volume on the Now Playing screen, or to scroll any list. Each
  detent gives a tick you can feel.
- **Touch screen**: tap buttons and rows, drag lists, and drag the ring drawn at the edge of the
  Now Playing screen.
- **Back arrow**: at the top of every screen, it returns to the screen you came from.
- **Power**: the switch turns the knob on from its battery. It also runs from USB-C. The plug's
  orientation matters only for flashing and the serial console: one way up connects to the chip
  this firmware runs on.

The knob is a remote control. Music plays on your phone, speaker, TV or computer through Spotify
Connect, and the knob needs Wi-Fi and a Spotify Premium account to control it.

## Main menu

<img src="images/main-menu.png" width="240" alt="Main menu">

| Entry       | Opens                                                   |
| ----------- | ------------------------------------------------------- |
| Playlists   | Your playlists, Liked Songs and Recently Played         |
| Now Playing | The song that is playing, with the playback controls    |
| Play on TV  | Starts Spotify on your TV, waking it first if it is off |
| Settings    | Wi-Fi and the linked Spotify accounts                   |

## Now Playing

<img src="images/now-playing.png" width="240" alt="Now Playing screen">

- **Album cover**: fills the screen, dimmed so the text and buttons stay readable.
- **Song and artists**: a title or artist list too long for the screen scrolls.
- **Play, pause, next, previous**: the three buttons in the middle. Previous goes back to the start
  of the song if it has played for more than 5 seconds.
- **Seek**: touch or drag the ring at the edge of the screen. Touches inside the ring do not seek.
- **Device name**: the chip under the back arrow shows where the music is playing. Tap it to
  [move playback to another device](#devices-and-play-on-tv).
- **Wi-Fi icon**: opens the [Wi-Fi settings](#wi-fi).
- **Queue button**: bottom right, opens the [queue](#queue).

### Shuffle

<img src="images/shuffle-states.png" width="360" alt="Shuffle button: off, on and Smart Shuffle">

The Shuffle button, bottom left, has three looks: off, on (green with a dot), and Smart Shuffle
(green with a sparkle).

- A tap switches between off and on, and the button changes at once.
- Smart Shuffle can only be turned on in the Spotify app. Spotify lets the knob see it but not set
  it. A tap on the knob while Smart Shuffle is on turns shuffle off.
- If Spotify refuses the change, the button goes back and a notice appears. Tap the notice to
  close it; it also closes by itself after a few seconds.

<img src="images/notice.png" width="240" alt="Notice over the Now Playing screen">

## Volume

<img src="images/volume-overlay.png" width="240" alt="Volume overlay">

- Turn the ring on the Now Playing screen. The level shows for 5 seconds.
- While the level shows, the ring at the edge of the screen is a volume slider: drag it to set the
  level. A dragged level lands on the same steps as the knob. Tap the level to close it early.
- A longer buzz means the device that is playing has no volume control.

Which volume the knob changes depends on where the music plays:

- **On the TV, or while nothing plays**: the Cast speaker set by `volume_ip`, for example the
  soundbar the TV plays through. This follows the knob without lag.
- **On any other device**: that device's Spotify volume.

## Playlists and songs

<img src="images/playlists.png" width="240" alt="Playlists screen">
<img src="images/songs.png" width="240" alt="Songs of a playlist">

- **Playlists**: Liked Songs and Recently Played come first, then your playlists with the ones you
  used most recently at the top. Tap one to open it.
- **Buttons under the playlist name**: shuffle the playlist, play it from the first song, or add
  all of its songs to the queue.
- **Song rows**: tap a song to play it in its playlist. Tap the icon on the right of a row to add
  that song to the queue.
- **Long playlists**: songs load a page at a time as you scroll, up to the first 5000.

## Queue

The queue button on the Now Playing screen lists the songs that play next. Tap one to play it now.

## Devices and Play on TV

<img src="images/devices.png" width="240" alt="Devices screen">

- **Devices**: tap the device name on the Now Playing screen to list your Spotify Connect devices.
  The one that is playing is marked. Tap another to move the music there. Picking the TV wakes it
  the same way Play on TV does.
- **Play on TV**: in the main menu. It starts the music on your TV. If the TV is off or its Spotify
  app is closed, the knob opens Spotify on it through Google Cast, which also wakes most TVs. The
  device chip shows the progress.

Play on TV and the Cast speaker volume need the `tv_name`, `tv_ip` and `volume_ip` settings; see
the [README](../README.md#settings).

## Spotify DJ

<img src="images/dj.png" width="240" alt="Spotify DJ talking">

While the Spotify AI DJ talks between songs, the knob shows "Spotify DJ". With the `dj_mute`
setting on (the default) it turns the volume to 0 while the DJ talks and puts it back when the next
song starts, unless you turned the knob in between.

## Settings

<img src="images/settings.png" width="240" alt="Settings screen">

### Wi-Fi

<img src="images/wifi.png" width="240" alt="Wi-Fi screen">
<img src="images/wifi-password.png" width="240" alt="Typing a Wi-Fi password">

- The list shows the networks in range, with the one in use ticked and its signal above the list.
- Tap a network and type its password on the keyboard to join it. The knob remembers it.
- On a mesh network the knob joins the strongest access point and moves to a clearly stronger one
  when its signal gets weak. A move interrupts the connection for about 4 seconds.
- If the network goes away, for example while the router restarts, the knob tries again every
  minute.

### Accounts

<img src="images/accounts.png" width="240" alt="Accounts screen">
<img src="images/account-link.png" width="240" alt="QR code to link an account">

The knob holds up to four Spotify accounts.

- **Switch**: tap an account.
- **Remove**: hold an account.
- **Add**: tap `Add account`, then scan the QR code with a phone that is on the same Wi-Fi. Approve
  the knob on Spotify's page and the knob switches to the new account. An account other than
  the one that owns your Spotify app has to be on the app's user list first; see
  [linking someone else's account](../README.md#link-someone-elses-account).

While the QR code is on screen, anyone on your Wi-Fi can link an account to the knob. Leave the
screen when you are done.

## Battery and buzz

- **Battery icon**: at the top of every screen, red below 10%. On USB it shows a charging symbol,
  because the knob cannot read the cell while USB powers it.
- **Buzz**: each detent of the ring ticks. To turn it off, set `volume_buzz` to 0; see the
  [README](../README.md#settings).

## Troubleshooting

| What you see                                      | What to do                                                                                                                                            |
| ------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------- |
| "No active device" on the Now Playing screen      | Nothing is playing anywhere. Start music in a Spotify app, tap the device name and pick a device, or use Play on TV.                                  |
| The Wi-Fi icon is crossed out                     | The knob is offline. Tap the icon and join a network. A wrong password is reported on the password screen.                                            |
| "Couldn't change shuffle"                         | Spotify refused the change or did not answer. Check that music is playing, then try again.                                                            |
| Shuffle will not go to Smart Shuffle              | Turn Smart Shuffle on in the Spotify app, from a playlist or Liked Songs. The knob cannot set it.                                                     |
| A longer buzz when you turn the ring              | The device that is playing has no volume control in Spotify.                                                                                          |
| Play on TV does not find the TV                   | Check the `tv_ip` and `tv_name` settings and that the TV is on the same network.                                                                      |
| The QR code page says the redirect does not match | The address in the `auth_redirect` setting is not in your Spotify app's Redirect URIs. See [linking an account](../README.md#link-a-spotify-account). |
| The knob says the account is not on the user list | Add the account to your Spotify app's user list. See [linking someone else's account](../README.md#link-someone-elses-account).                       |
