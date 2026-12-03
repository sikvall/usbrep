/* SPDX-License-Identifier: MIT */
/*
 * usb_ids.h - Lightweight lookup interface for the system usb.ids database
 */

#ifndef USBREP_USB_IDS_H
#define USBREP_USB_IDS_H

#include <stddef.h>
#include <stdint.h>

/**
 * usb_ids_lookup - Resolve USB vendor and product names from usb.ids
 * @vid:      16-bit USB Vendor ID
 * @pid:      16-bit USB Product ID
 * @vendor:   Output buffer for vendor name (set to "" if not found)
 * @vlen:     Size of @vendor in bytes
 * @product:  Output buffer for product name (set to "" if not found)
 * @plen:     Size of @product in bytes
 *
 * Searches standard Linux usb.ids locations (/usr/share/hwdata/usb.ids and
 * /usr/share/misc/usb.ids). If no database is installed, outputs empty strings
 * without error.
 */
void usb_ids_lookup(uint16_t vid, uint16_t pid,
		    char *vendor, size_t vlen,
		    char *product, size_t plen);

#endif /* USBREP_USB_IDS_H */
