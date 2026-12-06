# Inkwell Writerdeck — Implementation Plan (`WRITERDECK_IMPLEMENTATION.md`)

**Target Hardware:** Kindle Paperwhite 10th Generation (PW4 — `imx6sll`, Linux 4.1, BD71827 PMIC, 1072×1448 8-bit EPDC)  
**Base Project:** Inkwell (Alpine 3.24 `armv7` chroot over Amazon's stock kernel/bootloader)  
**Primary Bluetooth Reference:** [`zampierilucas/kindle-hid-passthrough`](https://github.com/zampierilucas/kindle-hid-passthrough)

---

## 1. Current Architecture

### 1.1 Boot, Startup, and Recovery
- **Upstart Hook (`src/linux/ownlinux.conf` → `/etc/upstart/ownlinux.conf`)**:
  - Triggers `start on starting dbus` as a `task`, holding `dbus` (and therefore `lab126`, X11, and Amazon's Java UI) while Inkwell runs.
  - Only activates if `/mnt/base-us/linux/BOOT_OWN` exists.
- **Boot Script (`src/linux/boot.sh` → `/mnt/us/linux/boot.sh`)**:
  - Copies itself to `/tmp/ownlinux-boot.sh` and logs to `/mnt/base-us/linux/boot.log`.
  - **One-shot crash guard**: Renames `BOOT_OWN` to `BOOT_OWN.trying` before chrooting; `own-init` re-arms `BOOT_OWN` after 20s of `home` staying alive.
  - **Stock UI escape**: If `STOCK_ONCE` exists, exits `0` immediately. During boot, `splash -w 1` waits 1 second for a power button press to fall back to stock Kindle UI cleanly.
  - **Hardware setup**: Detects PW4 via `/proc/device-tree/compatible` (`imx6sll`), reads `/etc/sysconfig/platform_variables`, swaps `g_mass_storage` → `g_ether` (USB networking), loads the Broadcom Wi-Fi driver (`wifim_START_CMD_wifi`), and waits up to 15s for the touch panel (`/proc/bus/input/devices` `B: ABS=`).
  - **Chroot**: Binds `/dev`, `/dev/pts`, `/proc`, `/sys`, and `/mnt/base-us` (`/mnt/us`) into `/mnt/own` (loop-mounted `alpine.img`, ext3) and runs `/sbin/own-init`.
  - **Exit handling**: Exit codes `10` (stock UI once via `STOCK_ONCE`), `11` (reboot), `12` (power off), `13` (5+ rapid crashes → leave `BOOT_OWN.trying` disarmed so next boot is stock).
- **Init (`src/rootfs/sbin/own-init`)**:
  - Mounts `/tmp` and `/run` (`tmpfs`), registers `/root/pkgs/*.apk` on first boot, restores frontlight brightness, brings up `usb0` (`192.168.15.244` + `udhcpd`), `dropbear` SSH (ports 22, 2222, optional Wi-Fi 2022), `wlan0` (`wpa_supplicant` + `udhcpc`), `ntpd` clock sync, `dashboard-fetch` loop, and `battery.log` logger.
  - Runs `home` in a restart loop with crash counting.
- **Install / Uninstall (`kindle/documents/Inkwell - install.sh`, `Inkwell - uninstall.sh`, `Inkwell - start.sh`, `Inkwell - off.sh`)**:
  - Scriptlets executed from the stock Kindle library; install copies `ownlinux.conf` to `/etc/upstart/` and touches `BOOT_OWN`; uninstall removes `ownlinux.conf` and `BOOT_OWN*`.

### 1.2 Application Registration & Launcher
- **Registry (`src/rootfs/etc/own/apps`)**: Pipe-delimited `Label|icon|command` file (up to 16 entries).
- **Launcher (`src/ui/home.c`)**: Reads `/etc/own/apps`, lays out a 3-column (≤9 apps) or 4-column (>9 apps) grid, draws line-art icons from `src/ui/icons.h`, supports drag-to-reorder (persisted to `/etc/own/apps`), shows clock/date/battery/Wi-Fi/USB status, frontlight slider, and `fork()`/`exec()`s the selected app binary.
- **Exit code propagation**: If a child app (e.g., `settings`) exits `10`, `11`, or `12`, `home` exits with that code so `own-init` and `boot.sh` perform stock boot, reboot, or power off.

### 1.3 Build Targets & Root Filesystem Construction
- **Cross-compilation (`tools/kcc`, `tools/kcross`)**: `clang --target=armv7-alpine-linux-musleabihf` linking statically against `downloads/sysroot` (musl + libc++ + compiler-rt).
- **Scripts**:
  - `build-ui.sh`: Compiles `src/ui/*.c` (and `src/chat/quill.c`, `quillcode.c`, `src/test/tap.c`) into `out/`.
  - `build.sh`: Freestanding ARMv7 build (`-nostdlib`) for `src/triking.c` (and previously `src/minecraft.c` + `src/rd/`).
  - `build-llm.sh`: Builds `inkllm` against `llama.cpp v0.7.0`.
  - `build-rootfs.sh`: Unpacks `alpine-minirootfs-3.24.2-armv7.tar.gz` + `PKGS` (`dropbear`, `busybox-extras`, `wpa_supplicant`, `tzdata`, `curl`, `mupdf-tools`, `python3`, `python3-pyc`), overlays `src/rootfs/`, copies `fonts/*.ttf` and `out/*` binaries, and builds `out/alpine.img` via `mke2fs` + `debugfs` + `e2fsck`.

### 1.4 Display, Touch, Power Management & Input Architecture
- **Display (`src/ui/eink.h`, `src/ui/board.h`)**:
  - Direct `/dev/fb0` 8-bit mmap with Lab126 EPDC ioctls (`MXCFB_SEND_UPDATE_PW4`, `WF_A2` for fast B&W typing/feedback, `WF_PW4_REAGL` for non-flashing partial grey, `WF_GC16` for full refresh).
  - `board.h` detects PW4 (`imx6sll`), sets `rotate=3` and `grayscale=1`, and abstracts `/sys/class/backlight/bl/` and `/sys/class/power_supply/bd71827_bat/`.
- **Sleep/Wake (`src/ui/sleep.h`)**:
  - `IDLE_SECS` (15 min) triggers `sleep_now()`, draws night sky or Dashboard sleep screen, turns off frontlight, writes `mem` to `/sys/power/state`, and restores screen/frontlight on wake.
- **Input (`src/ui/eink.h` lines 444–607)**:
  - `input_open()` scans `/dev/input/event0`..`event7`:
    - Opens the first device with `ABS_MT_POSITION_X` / `ABS_MT_POSITION_Y` as `touchfd`.
    - Opens up to two power-key devices (`onkey` or `power` on PW4: `bd71827-power` and `snvs-powerkey`) as `keyfd` and `keyfd2`.
    - **Closes all other `/dev/input/eventN` devices**, and `input_events()` only reads `EV_ABS`/`EV_SYN` from `touchfd` and `KEY_POWER` from `keyfd`/`keyfd2`.
  - **Gap for Bluetooth keyboards**: `eink.h` currently has no `EV_KEY` keyboard event type (`EV_KEY_PRESS` / keycode + modifiers), no scanning for keyboard `evdev` devices (or hotplug detection when a BT keyboard connects after an app starts), and `ui.h` (`text_entry`) / `notes.c` only accept on-screen touch keyboard events (`kb_tap`).

---

## 2. Components That Need Modification

| Area | Files | Purpose |
|---|---|---|
| **App Removal (Phase 2)** | `src/rootfs/etc/own/apps`, `build.sh`, `build-ui.sh`, `build-rootfs.sh`, `tools/fetch.sh`, `src/ui/icons.h`, `src/ui/eink.h`, `src/ui/arxiv.c`, `src/ui/chess.c`, `src/minecraft.c`, `src/rd/`, `src/doom/`, `build-doom.sh`, `fonts/DejaVuSans-Chess.ttf` | Remove Minecraft, Doom, arXiv, and Chess (note: `term.c` was also removed in the prior step; confirm whether to keep it removed). |
| **BT Daemon / Stack (Phase 3)** | `src/rootfs/sbin/own-init`, `src/rootfs/usr/local/bin/` (new BT service/CLI wrapper), `src/linux/boot.sh` (if BT firmware/UART/kernel module setup is needed), `build-rootfs.sh` (packages/modules) | Integrate `kindle-hid-passthrough` (userspace BT + UHID/uinput) into Alpine rootfs and non-fatal startup. |
| **System-Wide Keyboard Input (Phase 3)** | `src/ui/eink.h`, `src/ui/ui.h`, `src/ui/notes.c`, `src/ui/browser.c`, `src/chat/quill.c`, `src/ui/wifi.c`, `src/ui/sshapp.c`, `src/ui/books.c` | Add `EV_KEY` / keymap + modifier tracking (`Shift`, `Ctrl`, `Alt`, arrows, `Enter`, `Esc`, `Tab`, `Backspace`) and hotplug/periodic rescan of `/dev/input/event*` (or `uinput`/`uhid` device) so all compatible apps receive hardware keyboard input. |
| **Bluetooth Settings UI (Phase 3)** | New `src/ui/bluetooth.c` (or integrated into `settings.c` + launcher entry), `src/ui/icons.h`, `src/rootfs/etc/own/apps`, `build-ui.sh`, `build-rootfs.sh` | E Ink UI for BT enable/disable, scan, pair, connect/disconnect, paired devices, auto-reconnect toggle. |
| **Writerdeck Prep (Phase 4)** | `src/ui/eink.h` / `src/ui/ui.h` (input/text primitives), `/mnt/us/documents` or `/mnt/us/writing` layout, `WRITERDECK_IMPLEMENTATION.md` / design notes | Prepare shared keyboard navigation, document storage conventions, and autosave/text-buffer foundations without building the full editor yet. |

---

## 3. Bluetooth Integration Strategy (`kindle-hid-passthrough`)

### 3.1 How `kindle-hid-passthrough` Works
- Amazon's Kindle 4.1 kernel has incomplete/buggy in-kernel BlueZ/HID support for modern BLE/Classic HID peripherals.
- `kindle-hid-passthrough` bypasses the kernel Bluetooth stack by running **Bumble** (a userspace Python Bluetooth stack) directly against the Kindle's HCI transport and forwarding HID reports into the Linux kernel via **`/dev/uhid`** (using `uhid.ko` if not built into the kernel), which creates standard `/dev/input/eventX` devices (`hid-generic` / `input-event`).

### 3.2 PW4 Hardware & Inkwell Environment Investigation Checklist (Must Verify on Physical PW4)
Before finalizing implementation, the following must be probed on the target PW4 running Inkwell:
1. **Kernel `uhid` / `uinput` support**: Check `zcat /proc/config.gz` (or `/dev/uhid`, `/dev/uinput`, `/lib/modules/$(uname -r)`). If `/dev/uhid` is absent, determine whether `uhid.ko` from `kindle-hid-passthrough` matches the PW4's exact kernel `vermagic`.
2. **Bluetooth controller availability under `ownlinux.conf`**: Since `boot.sh` intercepts boot before `lab126` and Amazon's BT upstart jobs (`bt`, `bsa_server`, `bluedroid`), check:
   - Whether `/sys/class/bluetooth/hci0` exists at `own-init` time, or if the Broadcom/Cypress combo chip's UART (`/dev/ttymxc*`) needs firmware upload (`brcm_patchram_plus` / Amazon's BT init script) and `hciattach`.
   - Whether `kindle-hid-passthrough` talks to `hci-socket` (requires `hci0` up) or directly to the UART/HCI device.
3. **Classic HID vs. BLE HID**: Verify whether the target keyboard uses BLE HID (HOGP) or Bluetooth Classic HID, and confirm `kindle-hid-passthrough` + PW4 controller support for both.
4. **Python / Bumble dependencies in Alpine**: Inkwell already ships `python3` in `build-rootfs.sh`. We need to verify whether Bumble and its pure-Python/C dependencies (e.g., `cryptography` or `pycryptodome` if BLE pairing/SMP is used) can be packaged cleanly into `alpine.img` for `armv7` musl.

### 3.3 Integration Architecture
1. **Bluetooth Service (`bt-hid` / `kindle-hid-passthrough` daemon)**:
   - Managed via `own-init` (non-fatal background launch if enabled in `/mnt/us/linux/bt.conf`).
   - Exposes a simple local control interface (CLI / Unix socket / state files in `/run/own/bt/`) so `bluetooth.c` can query status, trigger scans (only when the UI requests it—no background scanning), pair, connect, disconnect, forget, and toggle auto-reconnect.
   - Persists paired device bond keys & auto-reconnect preferences on `/mnt/us/linux/bt/` so pairings survive rootfs rebuilds and reboots.
2. **Kernel → Inkwell Input Pipeline (`src/ui/eink.h`)**:
   - Extend `input_open()` to scan `/dev/input/event0`..`event15` for keyboard devices (`EV_KEY` capability with `KEY_A`..`KEY_Z` bits set, excluding `power`/`onkey` buttons).
   - Add lightweight periodic/on-wake/inotify rescanning so a Bluetooth keyboard that connects *after* an app is already open is picked up automatically without restarting the app.
   - Decode Linux `struct input_event` (`EV_KEY`, `value` 1 = press, 2 = repeat, 0 = release) with US QWERTY (and extensible) keymap + modifier state (`Shift`, `Ctrl`, `Alt`, `CapsLock`).
   - Emit structured key events (`EV_KEY_DOWN` or similar in `event`) carrying `key` (ASCII/Unicode or special key enum: `KEY_UP/DOWN/LEFT/RIGHT`, `ENTER`, `ESC`, `TAB`, `BACKSPACE`, `HOME`, `END`, `PGUP`, `PGDN`) and `mods` (`MOD_SHIFT`, `MOD_CTRL`, `MOD_ALT`).
   - Calling `evq_push()` on keyboard input automatically calls `idle_touch()`, preventing premature sleep while typing.
3. **Application Support**:
   - Update `text_entry()` in `src/ui/ui.h` so `Quill`, `Wi-Fi`, `Browser` URL bar, `SSH`, etc. immediately work with a physical keyboard.
   - Update `notes.c` to accept hardware keyboard typing + navigation (`Backspace`, `Enter`, arrows, `Esc` to exit).
   - Update `books.c` to support arrow keys / Space / PageUp / PageDown for page turns.
4. **Bluetooth Settings Screen (`src/ui/bluetooth.c`)**:
   - High-contrast E Ink UI following `wifi.c` / `settings.c` conventions:
     - Status banner (Disabled / Ready / Scanning / Connected to `<Device>`).
     - Enable / Disable toggle + Auto-reconnect toggle.
     - Paired devices list (Connect / Disconnect / Forget).
     - Discovered devices list (Scan button + Pair & Connect).
     - Large touch targets, `WF_A2` press feedback, `WF_GL16`/`WF_PW4_REAGL` partial updates.

---

## 4. Risks and Compatibility Considerations

1. **Kernel Module `vermagic` Mismatch**: If PW4 kernel 4.1 lacks built-in `uhid` or `uinput`, loading a prebuilt `uhid.ko` from another firmware version will fail (`Exec format error`). *Mitigation*: Probe `/dev/uhid` and `/dev/uinput` on the physical PW4 first; if needed, match exact kernel version or use `uinput`/bundled module from `kindle-hid-passthrough` verified for the PW4 firmware.
2. **Broadcom BT UART Initialization**: Because `ownlinux.conf` runs before Amazon's upstart Bluetooth jobs, `hci0` may not exist until firmware is loaded over UART. *Mitigation*: Inspect `/etc/upstart/` and `/usr/bin/bt*` on the stock rootfs (via PW4 SSH) to see how Amazon initializes the BT chip, and mirror only the minimal non-destructive initialization (never modifying stock partitions).
3. **Sleep / Wake Interaction (`sleep.h`)**: Suspending (`/sys/power/state` → `mem`) may power down the BT chip and drop the HID connection. *Mitigation*: On wake, check BT daemon health and trigger a single targeted reconnect if auto-reconnect is enabled; ensure `eink.h` re-opens any recreated `/dev/input/event*` device.
4. **Non-Fatal Boot Guarantee**: A hung or failing Bluetooth daemon must never block `home` or `own-init`. *Mitigation*: Launch BT initialization asynchronously in a background subshell with timeouts; if BT fails, log to `/var/log/own.log` and continue booting normally.
5. **Stock Kindle Compatibility**: Never modify Amazon's rootfs Bluetooth configs permanently; keep all Inkwell BT config/keys inside `alpine.img` and `/mnt/us/linux/bt/`.
6. **Battery Consumption**: Continuous BLE/Classic scanning drains battery rapidly. *Mitigation*: Only scan when the user taps **Scan** in the Bluetooth UI (with an automatic 15–20s timeout); when idle/disconnected, use targeted reconnect or passive state.

---

## 5. Proposed Implementation Order

1. **Git Branch & Baseline (Phase 6 prep)**:
   - Create branch `writerdeck` from the clean baseline and organize commits per milestone.
2. **Phase 2 — Remove Unwanted Applications**:
   - Ensure Minecraft, Doom, arXiv, and Chess (and confirm Terminal status) are cleanly removed from launcher, source, assets, and build scripts.
   - Run full ARMv7 cross-compile (`./build-rootfs.sh`) and verify all remaining apps build and stage cleanly.
3. **Phase 3a — PW4 Hardware Probe & BT Infrastructure**:
   - On physical PW4 (read-only inspection over SSH): check `/dev/uhid`, `/dev/uinput`, `/proc/bus/input/devices`, `hciconfig`/`/sys/class/bluetooth`, and Amazon's BT init scripts.
   - Integrate `kindle-hid-passthrough` (or adapted Bumble + UHID service) into `src/rootfs/` and `build-rootfs.sh`, with non-fatal startup in `own-init` and config in `/mnt/us/linux/bt/`.
   - Commit: `Integrate Bluetooth infrastructure`.
4. **Phase 3b — System-Wide Keyboard Input (`eink.h` / `ui.h` / Apps)**:
   - Add `EV_KEY` keyboard scanning, hotplug rescan, keymap, and modifier support to `src/ui/eink.h`.
   - Wire keyboard input into `ui.h` (`text_entry`), `notes.c`, `books.c`, `browser.c`, and `quill.c`.
5. **Phase 3c — Bluetooth Settings UI**:
   - Implement `src/ui/bluetooth.c` + icon + `/etc/own/apps` entry + `build-ui.sh`/`build-rootfs.sh` targets.
   - Commit: `Add Bluetooth settings UI` & `Update build configuration`.
6. **Phase 4 — Writerdeck Architecture Prep**:
   - Finalize shared editor/input/storage conventions (`/mnt/us/writing/` or `/mnt/us/notes/`) and document the design for the future Markdown writing application.
7. **Phase 6 & 7 — Build, Hardware Testing & Deliverables**:
   - Build `alpine.img` / release zip, test on physical PW4, verify recovery/rollback, and produce final documentation.
