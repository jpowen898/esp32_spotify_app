# Video short: script and shot list

A plan for a 35 to 45 second vertical video (YouTube Shorts, 9:16, 1080x1920) that shows what the
knob does and points people at the repository. Nothing here is filmed yet.

## The idea in one line

A tiny knob on the coffee table that runs Spotify on the TV: turn for volume, tap for everything
else.

## Shots

| #   | Time    | Shot                                                                                       | Caption on screen                | Voiceover                                                       |
| --- | ------- | ------------------------------------------------------------------------------------------ | -------------------------------- | --------------------------------------------------------------- |
| 1   | 0-3 s   | Close on the knob, album art showing. A hand turns the ring and the volume arc sweeps.     | I built a Spotify knob           | "I got tired of hunting for my phone to turn the music down."   |
| 2   | 3-8 s   | Wider: knob in the foreground, TV behind. Tap `Play on TV`; the TV wakes and music starts. | One tap: TV on, music playing    | "So this wakes the TV and starts Spotify on it."                |
| 3   | 8-13 s  | Over the shoulder: turn the ring, the soundbar's volume display follows each click.        | Real volume, no lag              | "The ring is the volume knob for the soundbar, click by click." |
| 4   | 13-18 s | Close: skip a song, the album art changes; drag the ring on the screen to seek.            | Skip, seek, shuffle              | "Skip, seek and shuffle are on the screen."                     |
| 5   | 18-24 s | Close: open `Playlists`, scroll with the ring, tap a song with its thumbnail.              | Every playlist, scrolled by knob | "Scroll your playlists with the ring and tap a song."           |
| 6   | 24-29 s | Tap the device name, pick the kitchen speaker; cut to that speaker playing.                | Move the music anywhere          | "Or send the music to another room."                            |
| 7   | 29-34 s | Phone scanning the QR code on the knob, then the new account name on the knob.             | Add an account with a QR code    | "Guests link their own account with a QR code."                 |
| 8   | 34-40 s | Knob held in the hand, then the repository page on a laptop.                               | Open source: ESP32-S3 + LVGL     | "It's a small ESP32 knob and the code is open source."          |

## Before filming

- Pick two or three albums with bright, simple covers; they read best on the round screen.
- Turn the room lights down a little and lock the phone camera's exposure and focus on the screen,
  or the display blows out to white.
- Film at 60 fps if the screen shows flicker bands at 30 fps.
- Use an account and playlists you are happy to show. Avoid showing the Wi-Fi list or the Settings
  screen, which name your network.
- Record the knob's ticks and the room's music with the phone; add the voiceover afterwards.
- Music in the video is the copyright risk: keep each song to a few seconds, or cover the room
  audio with a track from YouTube's audio library.

## Upload text

- **Title**: I built a Spotify knob for my TV (ESP32-S3)
- **Description**: A WaveShare ESP32-S3 knob that controls Spotify: volume on the ring, playlists,
  devices, one-tap Play on TV. Open source: https://github.com/jpowen898/esp32_spotify_app
- **Tags**: #esp32 #spotify #diy #smarthome #lvgl #maker
