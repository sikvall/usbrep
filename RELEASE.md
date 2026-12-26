# usbrep 1.0.0

**2026-12-26**

This is the first release of `usbrep`, the Linux USB & Cable Reporter.
The notes below cover the full path from the initial tree through 1.0.0.

`usbrep` inspects attached USB devices, Type-C ports, Power Delivery,
E-Marker cables, live charging, and USB4 / Thunderbolt routers. It reads
Linux `sysfs` directly, depends only on `libc` and `ncursesw`, and runs as
a normal user for ordinary inspection.

## Inspection

- USB bus, hub, device, and interface trees, with `usb.ids` names, cached
  descriptors, endpoints, BOS capabilities, class-specific summaries, and
  OS device-node mapping.
- Type-C ports, partners, Alternate Modes, Power Delivery objects, and
  E-Marker cable decoding, including Type-C to USB cross-links.
- Live charging and power telemetry for USB, battery, AC/Mains, and UPS
  supplies, with signed power and a short history sparkline.
- USB4 / Thunderbolt domains, routers, retimers, and domain security.

## Interfaces

- Interactive `ncursesw` TUI with tree navigation, details, search, help,
  hotplug highlighting, and retained unplugged nodes.
- Command-line dump, JSON, watch, selected device or port, and timestamped
  text or JSON report export.
- On-demand `sudo` debugfs probing only when sysfs lacks live voltage and
  current.

## Build and packaging

- Standalone `./configure` and `make` build, man page, and install.
- Parser unit tests via `make check`.
- Source tarball, binary bundle, checksums, and native packages through
  `make packages` and `make release`.

## Reliability

- Type-C ports resolve attached USB devices through hub-port links.
- PDO, SVID, and partner PD revision labels stay usable when firmware data
  is incomplete.

See `CHANGELOG.md` for the detailed history and `README.md` for build and
usage.
