---
name: preview-ui
description: Render the knob's LVGL screens on the host as PNGs and add or change hand-written screens. Use for any change under components/ui, or to on-screen text and layout, before asking for a flash.
---

# Preview the UI on the host

`tools/ui_snapshot.sh` builds LVGL, the generated screens and the hand-written UI for the host
with the firmware's own LVGL configuration, renders each screen state, and masks the corners the
round panel does not have.

```bash
idf.py build              # once: provides build/config/sdkconfig.h and managed_components/
tools/ui_snapshot.sh      # PNGs land in build/host/ui_snapshot/out/
```

Open the PNGs and check that nothing is clipped by the round edge, no text is cut off, and touch
targets do not overlap.

## Changing the UI

- `components/ui/generated/` is SquareLine output. Change it only through `sq_studio_prj/` in
  SquareLine Studio, which an agent cannot run: build new UI by hand instead.
- Hand-written screens follow `components/ui/ui_devices.c`: plain C and LVGL, no knowledge of
  Spotify, a callbacks struct passed to an init function that `main.cpp` calls after `ui_init()`
  with the LVGL lock held.
- `components/ui/ui_list.h` has the shared pieces: the list screen with a title, a note and
  tappable rows, the back button, and `ui_settings_add_entry()` for a new Settings entry.
- Add a render state to `tools/ui_snapshot/main.c` for every new screen and for each state that
  changes its layout (empty, loading, long text, scrolled).
- Fonts built in: Montserrat 12, 14, 16, 20, 26 and 40. Colours in use: accent `0x1DDA63`, text
  `0xB8D9CB`, secondary `0x808080`, row border `0x413C3C`.
- The panel is a 360 px circle: content at vertical offset `y` from the centre has
  `2 * sqrt(180^2 - y^2)` px of width.
- Encoder scrolling is per screen, in `user_encoder_loop_task` and `ui_update_task` in
  `main/main.cpp`.
- Event callbacks run in the LVGL task with the lock held. They must not block or take the lock;
  other tasks wrap LVGL calls in `ui_lvgl_lock(-1)` / `ui_lvgl_unlock()`.
