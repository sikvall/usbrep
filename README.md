# usbrep — Linux USB & Cable Reporter Tool

`usbrep` is an interactive, wide UTF-8 `ncursesw` tool written in C11 for Linux that inspects and reports comprehensive information about attached USB devices, hubs, controllers, USB Type-C ports, Power Delivery (PD) profiles, USB-C E-Marker cable chips, live charging telemetry, and USB4 / Thunderbolt routers and retimers.

It reads directly from Linux kernel `sysfs` interfaces with zero external USB library dependencies (`libc` + `ncursesw` only), runs as a normal user for everything possible, and uses the **UEI color profile** (adopted from [UEI-Logg](https://github.com/sikvall/UEI-Logg)).

---

## Features

- **USB Type-C, Power Delivery & E-Marker Cables (`/sys/class/typec`, `/sys/class/usb_power_delivery`)**
  - Port roles (Host/Device, Source/Sink, VCONN), PD revision, physical chassis location, and cross-linked USB bus devices (`Connected USB`)
  - Full **E-Marker cable chip decoding** (`id_header`, `cert_stat` USB-IF XID, `product` VID/PID/bcdDevice, HW/FW revision, max wattage/voltage/current, speed rating up to USB4 80 Gbps, EPR 240W, VBUS-through, SOP'' dual-plug, latency/length, and Active Cable VDO2 optical/retimer/thermal limits)
  - Expandable **Source & Sink Power Delivery Objects (PDOs)** (Fixed, Variable, Battery, and Programmable PPS profiles) for both ports and partners
  - Partner identity VDO decoding and Alternate Mode decoding (DisplayPort pin assignments, Thunderbolt)
- **Live Charging, PD & QC Power Telemetry (`/sys/class/power_supply`, `hwmon`, `/sys/class/extcon`)**
  - Polls live voltage, current, and calculated power (`V x A = W`) every second across USB-PD, PPS, QC / fast-charge supplies, `hwmon` mV/mA sensors, `extcon`, AC/Mains adapters, UPS units, and system batteries (`BAT*`)
  - Keeps a rolling ~60 second V/A/W history and draws a sparkline in the Details pane
  - **Signed power convention**: **positive** when this computer is receiving power (charging/sink), **negative** when transmitting power to an external device (sourcing, e.g. `12.00 V x -6.00 A = -72.00 W`)
- **USB Bus Topology, Binary Descriptors & OS Device Nodes (`/sys/bus/usb/devices`)**
  - Full bus/hub/device/interface tree with `usb.ids` vendor/product lookup, speeds, lanes, runtime PM uptime, and downstream hub power rollup (`mA`)
  - Parses cached sysfs binary `descriptors` and `bos_descriptors` (without root or waking suspended devices) for `bcdDevice`, Self/Bus-Powered, Remote Wakeup, IAD associations, BOS USB 2.0 Extension / SuperSpeed / SuperSpeedPlus capabilities, per-interface **Endpoints**, and HID/CDC/Audio/UVC class-specific summaries
  - Maps USB interfaces directly to Linux OS device nodes (`/dev/video*`, `/dev/ttyUSB*`, `/dev/ttyACM*`, `/dev/sd*`, `/dev/input/event*`, `net:<iface>`, `audio:<card>`, `hci*`)
- **USB4 / Thunderbolt (`/sys/bus/thunderbolt/devices`)**
  - Displays security domains (`security`, IOMMU DMA protection, deauthorization), host/device routers, cable/port retimers, generation, NVM firmware, authorization, and RX/TX lane speeds
- **Live Hotplug & Retention (`NETLINK_KOBJECT_UEVENT`)**
  - Reacts immediately when devices or cables are plugged in or removed
  - Newly connected items highlight in a vivid accent color (`[NEW]`) for **30 seconds** before returning to normal colors
  - Unplugged items stay in the tree greyed out (`[unplugged]`) with all gathered info intact and traversable, and are not re-probed until reconnected
- **Interactive TUI Ergonomics**
  - Flicker-free atomic `wnoutrefresh()` + `doupdate()` rendering
  - Scrollable Details pane (`Tab` or `[` / `]`), live case-insensitive search/filter (`/`), timestamped plain-text report export (`e`), and restrictive on-demand `sudo` debugfs probing (`p`) only when normal sysfs lacks live telemetry

---

## Requirements

- Linux (sysfs + `AF_NETLINK`)
- GCC (C11)
- GNU `make`
- `pkg-config`
- Wide-character `ncurses` development files (`libncursesw-dev` on Debian/Ubuntu, `ncurses-devel` on Fedora/RHEL, `ncurses` on Arch, `ncurses-dev` on Alpine)
- Optional: `usb.ids` (`usbutils` / `hwdata`) for human-readable vendor and product names

---

## Building & Installing

`usbrep` uses a standalone GNU-compatible `./configure` + `Makefile` build system (no Autotools required):

```bash
./configure
make all
sudo make install
```

`make install` installs the `usbrep` executable (`$(PREFIX)/bin/usbrep`), the man page (`$(PREFIX)/share/man/man1/usbrep.1`), and documentation (`LICENSE`, `README.md`, `CHANGELOG.md`) under `$(PREFIX)/share/doc/usbrep`.

Common configure and make options:

```bash
./configure --prefix=/usr          # Install under /usr instead of /usr/local
make install DESTDIR=/tmp/stage    # Staged installation
sudo make uninstall                # Remove installed binary, man page, and docs
make clean                         # Remove compiled objects and binary
make distclean                     # Also remove generated Makefile, config.h, dst/*
```

---

## Building Distribution Packages

Packaging targets output all built packages and recipes into `dst/`:

```bash
make dist       # Source tarball: dst/usbrep-<version>.tar.gz
make manuals    # Man page, gzipped man page, rendered text, and HTML if groff supports it
make bindist    # Portable binary tarball with stripped binary, manuals, and docs
make deb        # Debian / Ubuntu package: dst/usbrep_<version>-1_<arch>.deb
make rpm        # Red Hat / Fedora / RHEL .spec (and .rpm if rpmbuild is installed)
make arch       # Arch Linux PKGBUILD + tarball in dst/arch/ (runs makepkg if installed)
make alpine     # Alpine Linux APKBUILD + tarball in dst/alpine/ (runs abuild if installed)
make packages   # Build the source tarball and packaging targets into dst/
make release    # Full release: tests, binaries, manuals, source, native packages, SHA256SUMS
```

`make release` runs `make check`, then writes a complete release tree into `dst/`. It always builds the source tarball, stripped binary bundle, manuals, packaging recipes, and `SHA256SUMS`. It also builds every native package the host can produce: a `.deb` when `dpkg-deb` is available, an `.rpm` when `rpmbuild` is available, an Arch package when `makepkg` is available, and an Alpine package when `abuild` is available.

---

## Usage

```bash
usbrep                 # Launch the interactive ncursesw explorer
usbrep --dump          # Print the UTF-8 topology tree and node details
usbrep --json          # Print the full report as JSON to stdout
usbrep --device 3-4    # Dump one USB device subtree
usbrep --port port0    # Dump one Type-C port subtree
usbrep --watch         # Reprint the dump when topology or power changes
usbrep --watch --json  # Stream NDJSON snapshot/hotplug/power events
usbrep --export        # Write a timestamped text report and print its path
usbrep --export-json   # Write a timestamped JSON report and print its path
usbrep --version       # Show version, build date, author, and license
usbrep --help          # Show CLI options
make check             # Run the parser unit tests
man usbrep             # Read the installed manual page (or: man -l doc/usbrep.1)
```

### Interactive Controls

| Key | Action |
| --- | --- |
| `↑` / `↓` (or `k` / `j`) | Move selection (or scroll Details when Details is focused) |
| `→` (or `l`) | Expand collapsed node, or step into its first child |
| `←` (or `h`) | Collapse expanded node, or jump to its parent |
| `Enter` / `Space` | Toggle expand / collapse |
| `Tab` | Switch focus between Topology Tree and Details pane |
| `[` / `]` | Scroll Details pane up / down without leaving the tree |
| `/` | Live search/filter (`Enter` to keep, `Esc` to clear) |
| `?` | Toggle the keyboard help overlay |
| `e` | Export a timestamped text report (`usbrep-report-YYYYMMDD-HHMMSS.txt`) |
| `J` | Export a timestamped JSON report (`usbrep-report-YYYYMMDD-HHMMSS.json`) |
| `r` | Manually rescan Linux sysfs |
| `p` | On-demand `sudo` debugfs probe (only if normal sysfs lacks live V/A/W) |
| `q` / `Esc` | Quit (or clear active filter first on `Esc`) |

---

## Project Structure

- `src/` — C11 source and header files (Linux kernel coding style; `src/version.h` is the single source of version/build metadata)
- `tests/` — Parser unit tests (`make check`)
- `bin/` — Compiled binary (`bin/usbrep`)
- `dst/` — Distribution packages, tarballs, and packaging recipes
- `doc/` — Man page (`doc/usbrep.1`) and documentation
- `pck/` — Templates for Debian/Ubuntu, RPM, Arch Linux, and Alpine Linux
- `README.md` — Project overview, build, and usage guide
- `CHANGELOG.md` — Release history
- `PROJECT.md` — Architecture, design notes, and roadmap
- `LICENSE` — MIT License

---

## Author & License

Written by **Täpp Anders Sikvall** `<anders@sikvall.se>`.
Released under the **MIT License** — see [LICENSE](LICENSE).
