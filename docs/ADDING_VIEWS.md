# Adding a view to Inkwell

Inkwell’s screens are small, standalone C programs. Each program owns the framebuffer while it runs, draws directly into an 8-bit grayscale image, then asks the Kindle e-ink driver to update all or part of the panel. The home screen launches apps as child processes and redraws itself when they exit.

This guide covers a simple screen that can be opened from Home. It uses the same helpers as the Settings, Files, and Bluetooth screens.

## The pieces to know

- `src/ui/eink.h` opens the framebuffer and touch/power input. It defines screen dimensions `W`/`H`, drawing functions such as `fill` and `text`, update functions such as `flip` and `refresh`, and input events.
- `src/ui/gfx.h` adds anti-aliased shapes: `line`, `ring`, `disc`, `rrect_fill`, `rrect_line`, and `poly_fill`.
- `src/ui/ui.h` includes those headers plus shared UI helpers: `header`, `pill`, `hit`, `press_on`, `press_off`, `press_forget`, `toast`, and the on-screen text-entry UI. Include only `ui.h` in a normal view; it includes the other headers.
- `src/ui/home.c` reads `/etc/own/apps`. Each app is a separate process, so a view’s `main()` returning takes the user back Home.
- `src/ui/icons.h` contains the home-screen icon drawings and maps icon names to them.

Coordinates are pixels from the top left. The framebuffer is grayscale: `BLACK` and `WHITE` are available, and values between them are gray (`0x80` is middle gray). Common fonts include `f_ui`, `f_ui_bold`, `f_serif`, and `f_serif_bold`.

## A minimal view

Create `src/ui/example.c`:

```c
#include "ui.h"

static rect action_btn;

static void draw_page(void) {
    header("Example");                 /* clears the page, draws title/back */
    text(&f_ui, 34, MARGIN, 230, "A new Inkwell view", BLACK);

    action_btn = (rect){MARGIN, 340, W - 2 * MARGIN, 100};
    pill(action_btn, "Do something", 0);
    flip();                             /* submit the grayscale screen update */
}

int main(void) {
    if (fb_open() || fonts_load()) return 1;
    input_open();
    draw_page();

    for (;;) {
        event e = input_wait(-1);       /* wait for input; -1 means no timeout */

        if (e.type == EV_POWER) {
            sleep_now();                /* common Kindle sleep handling */
            draw_page();                /* redraw after wake */
            continue;
        }

        if (e.type == EV_DOWN) {        /* finger landed: show press feedback */
            if (hit(back_btn, e.x, e.y)) press_on(back_btn);
            else if (hit(action_btn, e.x, e.y)) press_on(action_btn);
            continue;
        }

        if (e.type != EV_TAP) continue; /* ignore EV_MOVE and idle events */

        press_forget();                 /* the next draw replaces pressed pixels */
        if (hit(back_btn, e.x, e.y)) return 0;
        if (hit(action_btn, e.x, e.y)) {
            toast("Action tapped");
            draw_page();
        }
    }
}
```

`header()` gives you the standard back arrow. Its hit rectangle is `back_btn`, declared by `ui.h`. A tap event’s `x,y` are the finger’s starting position; `ux,uy` are where it lifted, which is useful for detecting swipes. `EV_DOWN` is for immediate visual press feedback. Most views can ignore `EV_MOVE`.

For a control that changes only a small area, redraw that area and call `refresh(x, y, w, h, WF_GL16, 0, 0)`. For a normal page redraw, use `flip()`: it sends a partial grayscale refresh and periodically does a full refresh to reduce ghosting. `flip_flash()` forces a full flash. `refresh_all()` forces and waits for a full update, so use it sparingly. The first large update after another app starts is specially handled in `eink.h`.

## Add it to the build and Home

1. Add `example` to the app loop in `build-ui.sh`:

   ```sh
   for p in home splash wifi bluetooth settings notes sketch browser term books sshapp example; do
   ```

2. Add a row to `src/rootfs/etc/own/apps`:

   ```text
   Example|drop|/usr/local/bin/example
   ```

   The fields are `Label|icon-name|command`. Home reads this file to build its app grid. Use an existing icon name for now, or add a new `icon_example()` drawing and its name dispatch in `src/ui/icons.h`.

3. Add `example` to the binary copy loop in `build-rootfs.sh`:

   ```sh
   for p in home splash wifi bluetooth settings notes sketch browser term books sshapp quill quill-code inkllm tap example; do
   ```

4. Build the UI with `./build-ui.sh`. Build a Kindle image with `./build-rootfs.sh`; the resulting image is `out/alpine.img`. The UI build is cross-compiled by `tools/kcc` for the Kindle’s ARM Linux environment.

## Keep views responsive on the Kindle

- Keep rendering bounded. Draw visible rows only, and paginate or scroll long lists. `files.c` and `notes.c` are useful list examples.
- Avoid doing slow work inside the event loop. Load or calculate data before drawing, or run expensive work in a child process and show a waiting state. Don’t repeatedly scan a large directory on every tap.
- Avoid large temporary buffers and per-row allocations. The Kindle has limited memory; prefer fixed, reasonably sized arrays and cap the number of loaded entries.
- Don’t redraw the whole screen for a tiny change. Use a partial `refresh` for small controls and `flip()` for full-page redraws.
- If a view starts another UI program, wait for the last screen update before launching it, then drain old input and call `screen_taken_back()` before drawing again. `files.c`’s `open_reader()` shows this handoff.
- Check return values from file, process, and device operations. A missing file, unavailable device, or failed child process should produce an on-screen message instead of a tight retry loop.

## Existing views worth reading

- `src/ui/settings.c`: standard page, cards, buttons, and tap handling.
- `src/ui/files.c`: paginated list, directory access, and handoff to Books.
- `src/ui/bluetooth.c`: status view talking to a local service over a Unix socket.
- `src/ui/notes.c`: list and editor state, autosave, and text input.
- `src/ui/books.c`: the more complex example; it keeps rendering work in a helper process.

There is no general-purpose desktop UI previewer in this project. The compiled programs need the Kindle framebuffer and input devices, so final layout and touch behavior are checked on the device. For quick design iteration, keep the drawing functions separate from input and data access; that makes the geometry easier to adjust without changing the app logic.
