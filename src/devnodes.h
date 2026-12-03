/* SPDX-License-Identifier: MIT */
/*
 * devnodes.h - Map Linux USB interfaces to their OS /dev nodes
 */

#ifndef USBREP_DEVNODES_H
#define USBREP_DEVNODES_H

#include <stddef.h>

/**
 * usbrep_find_iface_devnodes - Discover OS device nodes bound to an interface
 * @iface_dir: Sysfs directory of a USB interface (e.g. .../3-4/3-4:1.0)
 * @out:       Output buffer for comma-separated device node summary
 * @out_len:   Size of @out in bytes
 *
 * Inspects standard Linux subsystem subdirectories under @iface_dir
 * (video4linux, tty, net, bluetooth, sound, input, block) without root.
 */
void usbrep_find_iface_devnodes(const char *iface_dir,
				char *out, size_t out_len);

#endif /* USBREP_DEVNODES_H */
