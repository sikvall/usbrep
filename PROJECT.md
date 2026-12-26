# usbrep — Project Plan & Architecture

`usbrep` is an interactive Linux USB Reporter Tool written in C11 that inspects and reports comprehensive information about attached USB devices, hubs, controllers, USB-C ports, Power Delivery contracts, and cables.

---

## Core Technical Decisions

| Aspect | Choice | Notes |
| --- | --- | --- |
| **Target OS** | Linux | Uses Linux kernel interfaces directly |
| **Language** | C11 (`-std=c11`) | Strict warnings (`-Wall -Wextra`), portable POSIX/Linux C11 |
| **Natural Language** | English | All UI text, documentation, and comments |
| **Toolchain** | GCC | Standard GNU C compiler |
| **Build System** | GNU-compatible `./configure`, `make all`, `make install` | Standalone POSIX-shell `./configure` + `Makefile.in` (avoiding Autotools for now) |
| **UI** | Interactive TUI via `ncursesw` | Wide-character UTF-8 aware ncurses (`setlocale(LC_ALL, "")`, Unicode box/tree drawing) |
| **USB Data Layer** | Direct Linux kernel interfaces | Zero extra USB library dependencies (`libc` + `ncursesw` only) |
| **Coding Style** | Linux kernel style (Linus Torvalds) | Easy to read, shallow nesting, heavily documented |
| **Privileges** | Normal user by default, `sudo` on demand | Prompt for `sudo`/password only when a privileged probe is required |
| **Git Workflow** | User performs all commits | Assistant provides summaries and suggested commit messages on request |

---

## Coding Style & Documentation Standards

All C11 code follows the [Linux kernel coding style](https://www.kernel.org/doc/html/latest/process/coding-style.html) with an emphasis on clarity and thorough documentation:

- **Indentation**: Hard tabs (`\t`, 8-column width). Keep nesting shallow (extract helper functions rather than indenting more than 3 levels).
- **Line width**: Target 80 columns (break long expressions cleanly for readability).
- **Braces**: K&R style — opening `{` on the same line for `if`/`else`/`for`/`while`/`switch`; opening `{` on its own line for function definitions.
- **Naming**: Clear, descriptive `snake_case` for functions, variables, and structs (`UPPER_SNAKE_CASE` for macros and enum constants). Prefer explicit `struct foo` over `typedef` aliases.
- **Control flow & cleanup**: Small, single-purpose functions; centralized `goto out` / `goto err_*` cleanup labels for resource management.
- **Documentation**:
  - File-header banner comment summarizing each `.c`/`.h` module's role and ownership.
  - Kernel-doc style (`/** ... */`) comments on all public functions, structs, and enums documenting parameters, return values, and ownership/lifetime rules.
  - Concise inline comments explaining *why* (USB spec rules, sysfs quirks, binary offsets), not restating the obvious.

---

## Directory Structure

- `src/` — C11 source and header files
- `tests/` — Parser unit tests (`make check`)
- `bin/` — Compiled binaries (`usbrep`)
- `dst/` — Distribution artifacts / release tarballs
- `doc/` — Documentation and man pages
- `README.md` — Project overview and latest info
- `CHANGELOG.md` — Release history and changes
- `PROJECT.md` — Plans, architecture, and ideas (this file)

---

## Data Collection Strategy (Direct Linux Kernel Interfaces)

Instead of requiring `libusb` or `libudev`, `usbrep` reads Linux kernel interfaces directly. This keeps dependencies minimal (`libc` + `ncursesw`), works cleanly without `root` for almost all data, avoids waking suspended devices, and exposes USB-C/cable details that `libusb` cannot see.

### Primary Data Sources

1. **USB Topology & Devices (`/sys/bus/usb/devices/`)**
   - Bus, root hub, hub port hierarchy, and device tree
   - USB specification version, negotiated speed (`1.5` Mbps up to USB4/80 Gbps), device class/subclass/protocol
   - Vendor ID, Product ID, BCD device revision, manufacturer/product/serial strings
   - Bound kernel drivers per interface and device node paths
   - Power budget (`bMaxPower`), runtime power management status (`active`/`suspended`, autosuspend delay, active/suspended durations)
   - Cached raw binary `descriptors` and `bos_descriptors` files: parsed in C11 for Device, Configuration, Interface, Endpoint, IAD, HID, CDC, Audio, UVC, and BOS/SuperSpeed/USB2-Extension descriptors without needing to open `/dev/bus/usb/*`

2. **USB-C Ports, Power Delivery & Cables (`/sys/class/typec/`)**
   - Port capabilities: data role (`host`/`device`), power role (`source`/`sink`), preferred role, orientation, USB-C current/PD revision
   - **Cables (`portN-cable`, `portN-plugN`)**: active vs. passive, USB-PD revision, plug type, e-marker identity VDOs (cable speed rating, current/voltage rating, length/type where exposed)
   - **Partners (`portN-partner`)**: PD support, active Power Delivery contracts, Source/Sink PDOs (voltage & current profiles), Alternate Modes (DisplayPort, Thunderbolt, etc.)
   - **Port-to-USB correlation**: mapping physical USB-C ports (`typec/portN`) to their corresponding USB bus ports/devices where exposed via sysfs symlinks (`usb_port`)

3. **Live Hotplug Monitoring (`NETLINK_KOBJECT_UEVENT`)**
   - Direct `AF_NETLINK` socket listening for kernel `usb` and `typec` add/remove/change events
   - Allows the interactive TUI to refresh automatically when devices or cables are plugged in or removed

4. **Human-Readable ID Lookup (`usb.ids`)**
   - Reads the system `usb.ids` database (e.g., `/usr/share/hwdata/usb.ids`, `/usr/share/misc/usb.ids`) when present to resolve Vendor, Product, Class, Subclass, and Protocol names

5. **Future Optional Active Probing**
   - If active querying is ever needed (e.g., reading uncached string descriptors or HID report descriptors when run with sufficient privileges), we can add either direct `<linux/usbdevice_fs.h>` ioctls or an optional `./configure --with-libusb` toggle without changing the core architecture.

---

## Build System Design

A lightweight, GNU-compatible build system without Autotools:

- `./configure` (POSIX shell):
  - Supports `--prefix=DIR`, `--bindir=DIR`, `--mandir=DIR`, `--docdir=DIR`, `--help`
  - Respects `CC`, `CFLAGS`, `LDFLAGS`, `PKG_CONFIG`
  - Detects `gcc`, C11 support, `pkg-config`, and `ncursesw` headers/libs
  - Generates `Makefile` (from `Makefile.in`) and `src/config.h`
- `make all`: builds `bin/usbrep`
- `make install` / `make uninstall`: installs/removes binary, man page (`doc/usbrep.1`), and docs (`LICENSE`, `README.md`, `CHANGELOG.md`), respecting `DESTDIR`
- `make clean` / `make distclean`: removes build outputs / generated config and `dst/*`
- `make dist` / `deb` / `rpm` / `arch` / `alpine` / `packages`: builds source tarball, native `.deb`/`.rpm` packages, and cross-distro recipes into `dst/`
- `make manuals` / `bindist` / `release`: renders manuals, builds a portable stripped binary tarball, and produces a full release with checksums plus every native package the host can build
- `src/version.h`: single source of truth for name, version, build date, author, and license (parsed directly by `./configure`)

---

## Interactive TUI Vision (`ncursesw`)

- Full UTF-8 wide-character rendering with clean box-drawing and tree glyphs
- **UEI Color Profile** (adopted from [UEI-Logg](https://github.com/sikvall/UEI-Logg)): deep navy blue background (`17`), bright sun yellow text/labels (`221`), forest green borders (`29`), amber/gold active border (`178`), chalk white titles (`255`), warm orange on sea blue selection (`208`/`24`), and dark grey on light grey top/bottom bars (`236`/`250`), with 8-color fallbacks
- Guided navigation with clear header, context-sensitive help bar, and keyboard shortcuts
- Views / capabilities to build out:
  - **Device Tree View**: interactive collapsible/navigable USB bus & hub topology
  - **USB-C & Cables View**: dedicated overview of Type-C ports, attached cables (e-marker/PD capabilities), and partners
  - **Detailed Inspector Pane**: tabbed or scrollable breakdown (Summary, Descriptors, Power, Drivers, Type-C/Cable)
  - **Live Event Feed / Auto-Refresh**: real-time notifications on plug/unplug via `NETLINK_KOBJECT_UEVENT`
  - **Newly attached items**: highlighted in a spiced-up accent color for 30 seconds, then smoothly return to normal colors
  - **Unplugged items**: greyed out while retaining all previously gathered information so the user can continue traversing and inspecting them; not re-probed until reconnected
- **Privileged Probing**: run as a normal user for everything sysfs exposes; only ask for `sudo` and password when an action explicitly requires elevated privileges
  - **Search / Filter**: quickly find devices by name, VID:PID, speed, or driver
  - **Export / Report**: save a full text or structured report for the selected device or entire system

---

## Current Project Status (`v1.0.0` — 2026-12-26)

All five initial milestones are **implemented, verified, and packaged**:

- **Build & Packaging**: `./configure && make all && make release` passes with **0 compiler warnings** (`-std=c11 -Wall -Wextra -Wpedantic`), **0 Linux kernel coding-style issues**, and **0 man-page warnings** (`doc/usbrep.1`). A full release writes the stripped binary bundle, manuals, source tarball, `.deb`, packaging recipes, and `SHA256SUMS` into `dst/`, plus any other native packages the host toolchain can build.
- **Modular Source Layout (`src/`)**:
  - Core & Entry: `version.h`, `config.h.in`, `usbrep.h`, `main.c`, `tree.c`
  - Sysfs & Telemetry: `sysfs_util.c/h`, `typec.c/h`, `power.c`, `usb_bus.c`, `usb_desc.c/h`, `devnodes.c/h`, `usb4.c`, `usb_ids.c/h`
  - Hotplug, Privileges & Export: `hotplug.c/h`, `priv.c/h`, `export.c/h`
  - Interactive TUI: `theme.c/h` (UEI palette), `ui_details.c/h` (scrollable Details and ~60s power sparkline), `ui.c/h` (flicker-free `wnoutrefresh`/`doupdate`, live search `/`, help `?`, export `e`/`J`, probe `p`)
  - Tests: `tests/test_parsers.c` (`make check`)

### Completed Milestones

- [x] **Milestone 1 — Project Scaffold, Build System & Packaging**
  - `./configure`, `Makefile.in`, `src/version.h`, `LICENSE` (MIT), `doc/usbrep.1`, and `pck/` templates (`deb`, `rpm`, `arch`, `alpine`).
- [x] **Milestone 2 — Sysfs USB Enumeration, `usb.ids` & OS `/dev/*` Mapping**
  - `/sys/bus/usb/devices/` hierarchy, `usb.ids` lookup, hub downstream power rollup, uptime/PM stats, and OS device-node mapping (`/dev/video*`, `/dev/tty*`, `/dev/sd*`, `/dev/input/event*`, `net:*`, `audio:*`, `hci*`).
- [x] **Milestone 3 — Binary USB Descriptor & Endpoint Parser**
  - Parses cached sysfs `descriptors` (`bcdDevice`, Self/Bus-Powered, Remote Wakeup, and per-interface endpoint addresses, transfer types, max packet sizes, and polling intervals).
- [x] **Milestone 4 — USB-C, Power Delivery, E-Marker Cables, Live Telemetry & USB4**
  - Full `/sys/class/typec/` and `/sys/class/usb_power_delivery/` PDOs, full E-Marker VDO1/VDO2 cable chip decoding, Partner & DisplayPort AltMode VDO decoding, Type-C↔USB device cross-linking, universal `/sys/class/power_supply/` + `hwmon` + AC/Mains + `BAT*` + `extcon` 1-second live signed V/A/W telemetry with ~60s history, and `/sys/bus/thunderbolt/devices/` USB4/Thunderbolt domains, routers, and retimers. CLI `--watch`, `--device`, and `--port` cover live and selected-node dumps.
- [x] **Milestone 5 — Live Netlink Hotplug, UEI TUI & Report Export**
  - `NETLINK_KOBJECT_UEVENT` live updates with 30-second Coral Pink `[NEW]` highlights and greyed-out retained `[unplugged]` nodes, flicker-free UEI TUI, scrollable Details (`Tab`/`[`/`]`), live search (`/`), report export (`e`), and restrictive on-demand `sudo` debugfs probe (`p`).

### Completed after `v0.1.0`

- [x] Type-C ↔ USB device mapping via hub-port `device` symlinks (`usbN-portM` / `usbN_portM`)
- [x] Honest PDO labels when firmware reports current without voltage
- [x] JSON / structured report export alongside plain-text reports (`--json`, `--export`, `--export-json`)
- [x] Deeper BOS / SuperSpeedPlus / HID / UVC / Audio / CDC class-specific binary descriptor decoding
- [x] Automated unit test suite for binary descriptor, PDO, and E-Marker VDO decoders (`make check`)

### Future Ideas

- [ ] Optional inline USB-C PD/QC hardware meter support (e.g., Power-Z KM003C, FNIRSI FNB48/FNB58) for 10–100 Hz live V/A/W and D+/D- QC voltage inspection
