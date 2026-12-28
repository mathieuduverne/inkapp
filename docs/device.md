# The Kobo Libra Colour, as a machine

What was measured on the device (firmware 4.46.23852, December 2026) and decides how the core is written. Marks: everything here was read or timed on a Kobo, unless it says "from the source".

## Hardware and system

| | | What it means |
|---|---|---|
| CPU | MediaTek MT8113 (the kernel says MT8110, MT8512): 2 Cortex-A53 in 32-bit mode, 0.6 to 2 GHz, NEON and VFPv4, no fp16 nor dot product | XNNPACK runs its fp32 and int8 NEON kernels |
| Second core | Off at rest. It comes online a few seconds into drawing, and stays under load | Count on one core |
| Memory | 965 MB, about 680 MB free with Nickel running, no swap | Speed is the limit, not memory |
| System | Linux 4.9, 32-bit, `HZ=100`, BusyBox 1.31. glibc 2.19, libstdc++ 6.0.12, OpenSSL 1.0.0, Qt 5.2.1 | Link statically: nothing then depends on the firmware |
| Storage | `/mnt/onboard` is FAT, `/tmp` is in memory | A program running from `/mnt/onboard` keeps the storage busy |
| Screen | 1264×1680, 300 dpi, 32 bits per pixel, colour filter (Kaleido) | FBInk knows the rotation and touch transform |

Preview firmware (5.x, 6.x) breaks NickelMenu: keep `AcceptPreviewUpgrades` off in `Kobo eReader.conf`.

## Input

| Node | What | Who gets it |
|---|---|---|
| event0 `gpio-keys` | Page buttons, cover | Nickel holds it: grabbing fails, and no event arrives |
| event1 `Elan Touchscreen` | Fingers and stylus | Ours once grabbed |
| event2 `kx122-accel` | Accelerometer | Leave it to Nickel |
| event3 `bd71828-pwrkey` | Power button | Nickel, as event0 |

- **Sleep cannot be seen as a key.** It is noticed from the screen (Nickel draws its sleep screen) and from the clock jumping at wake-up.
- **The stylus reports 257 times a second** (median), with pressure up to 3300, tilt, and the distance above the glass. One second of writing is about 250 points: recognition resamples them.
- **`BTN_TOUCH` is set while the stylus only hovers.** Contact is judged by the pressure of the slot.
- `BTN_STYLUS` is the eraser end, `BTN_STYLUS2` the side button. `KEY_BATTERY` (236) comes with each approach of the pen: ignore it.
- **Keep the panel until the pen has left.** An app that quits on touch-down and lets go at once gives the end of the tap to Nickel, which opens whatever is under it. The panel is also grabbed before anything is drawn, and what it sent before the first frame is dropped.

## Screen

- Waveforms can be read at runtime in `/sys/class/graphics/fb0/device/waveform_modes`. DU is the fast one: black and white only, and **a pixel asked for grey stays as it was**. A picture with greys sent with DU falls apart when it moves (`canvas_show_fast` sends what DU can show).
- A DU refresh takes about 260 ms. Sent more often, old positions trail behind.
- Before the first frame, wait until the framebuffer has been still for 250 ms: otherwise the menu Nickel was closing stays faintly visible. `fbink_wait_for_any_complete` is not available on this kernel.
- Never read `/proc/hwtcon` from an app: each read logs a kernel error.
- `PM: Device 14000000.hwtcon failed to suspend` shows up when something refreshes while Nickel tries to sleep. Its cause is not fully known.

## Files that read back old over USB

A file written on the Kobo can show **old contents** on the computer. The kernel shares the storage by reading the disk through its page cache (`f_mass_storage.c`), and a file written on the Kobo does not pass through that cache. FAT does not empty it when it is unmounted; it goes only when the last program using the storage does. So one program that keeps a file open while Nickel shares the storage is enough, and the computer reads again what it had read there before.

- The files are intact on the Kobo. **Restart it, then connect it**, and delete or replace nothing because of what the computer showed before.
- Every inkapp program quits when a cable is plugged in, and empties that cache when it gives the screen back (`disk_forget_cache`).
- `progress.txt` ends with a check sum and keeps a copy of an earlier day, whatever happens.
- macOS also keeps blocks of its own: eject before the Kobo writes, connect again before reading.

## ExecuTorch

- Built with musl, cpuinfo reads no CPU features, and XNNPACK refuses to start (status 0x5): `core/src/ml/cpuinfo_musl.c`. qemu hides the problem, because it reports another architecture number.
- Loading packs the weights, and the first run of a method is up to 7 times slower than the next ones. Load once, when the app opens.
- One method per length, with XNNPACK's weight cache, needs 13 to 40 MB. The same network with its LSTM unrolled into 205 pieces needed 172 MB.
- Speeds and limits: [executorch.md](executorch.md).
