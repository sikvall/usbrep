# Changelog

All notable changes to `usbrep` are documented in this file.

## [1.0.0] - 2026-12-26

### Added
- `--watch` live CLI mode, including `--watch --json` NDJSON events.
- `--device ID` and `--port ID` dump a single USB or Type-C subtree.
- TUI `?` help overlay listing keyboard shortcuts.
- AC/Mains and UPS supplies in the power section.
- USB4 domain nodes with `security`, IOMMU DMA protection, and deauthorization.
- Rolling ~60s power history sparkline in the Details pane.
- `--json`, `--export`, and `--export-json` CLI modes, plus TUI `J` JSON export.
- `--dump` now includes per-node details (roles, connected USB devices, endpoints, BOS, class-specific summaries, and power telemetry).
- Cached `bos_descriptors` parsing for USB 2.0 Extension, SuperSpeed, SuperSpeedPlus, Container ID, Platform, and Billboard capabilities.
- HID, CDC, Audio, and UVC class-specific descriptor summaries, IAD associations, and SuperSpeed endpoint companions.
- Parser unit tests (`make check`) for PDO labels, hub-port names, E-Marker VDOs, USB descriptors, and BOS decoding.
- `make release` builds a full release into `dst/`: stripped binary bundle, manuals, source tarball, checksums, `.deb`, and any other native packages the host can build.

### Fixed
- Type-C ports now resolve attached USB devices through hub-port `device` symlinks, so `usb3-port5` is no longer treated as device `3-5`. USB4 `usbN_portM` links are recognized.
- PDO labels report `voltage n/a` when firmware publishes current without a usable voltage.
- Alternate Mode SVIDs such as `17ef` resolve to vendor names from `usb.ids` when available.
- Partner PD revision `0.0` is treated as unknown.

## [0.1.0] - 2026-12-03

### Added
- **Build & Packaging System**
  - Standalone GNU-compatible `./configure` script and `Makefile.in` (no Autotools) supporting `--prefix`, `--bindir`, `--mandir`, `DESTDIR`, `make all`, `make install`, `make uninstall`, `make clean`, `make distclean`, and `make dist`.
  - Cross-distro packaging templates under `pck/` and Make targets (`make deb`, `make rpm`, `make arch`, `make alpine`, `make packages`) outputting into `dst/`.
  - Single-source-of-truth version/build metadata header (`src/version.h`) with author credit and MIT `LICENSE`.
  - Manual page (`doc/usbrep.1`), installed by `make install`.
- **Linux Sysfs USB, Type-C, Cable, Power & USB4 Scanners**
  - USB Type-C port, partner, Alternate Mode (DisplayPort pin decoding, Thunderbolt), and USB Power Delivery Object (PDO) scanner (`/sys/class/typec`, `/sys/class/usb_power_delivery`).
  - Full USB-C E-Marker cable chip VDO decoder (`id_header` VID/PID lookup, USB-IF XID, HW/FW versions, wattage/voltage/current, speed rating up to USB4 80 Gbps, EPR 240W, VBUS-through, SOP'', latency/length, and Active Cable VDO2 optical/retimer/thermal limits).
  - Universal live charging/PD/QC power supply, `hwmon` mV/mA fallback, system battery (`BAT*`), and `extcon` scanner with 1-second live telemetry and signed power calculation (positive = receiving, negative = transmitting).
  - USB bus/hub/device/interface scanner (`/sys/bus/usb/devices`) with `usb.ids` lookup, cached binary USB descriptor & endpoint parser, runtime PM uptime, hub downstream power rollup (`mA`), and OS `/dev/*` device-node mapping (`/dev/video*`, `/dev/tty*`, `/dev/sd*`, `/dev/input/event*`, `net:*`, `audio:*`, `hci*`).
  - USB4 / Thunderbolt host/device router and retimer scanner (`/sys/bus/thunderbolt/devices`).
  - Type-C port to connected USB device cross-linking.
- **Interactive Wide-UTF-8 `ncursesw` TUI**
  - UEI color profile (adopted from UEI-Logg) with 256-color and 8-color fallbacks.
  - Flicker-free atomic `wnoutrefresh()` + `doupdate()` rendering.
  - Intuitive `Up`/`Down`/`Left`/`Right` tree traversal, `Tab` focus switching with scrollable Details pane (`[` / `]`), live case-insensitive search/filter (`/`), and timestamped plain-text report export (`e`).
  - Live `NETLINK_KOBJECT_UEVENT` hotplug monitoring: newly connected items highlight in Coral Pink (`[NEW]`) for 30 seconds; unplugged items remain traversable and greyed out (`[unplugged]`) without re-probing until reconnected.
  - Restrictive on-demand `sudo` debugfs probe (`p`) for `/sys/kernel/debug/usb/ucsi` and `tcpm` only when normal sysfs lacks live V/A/W.
  - Non-interactive `--dump`, `--version`, and `--help` CLI flags.
- **Documentation & Code Quality**
  - Modularized C11 codebase adhering to the Linux kernel coding standard (`0` compiler warnings under `-std=c11 -Wall -Wextra -Wpedantic`).
  - Comprehensive `README.md` and `PROJECT.md`.
