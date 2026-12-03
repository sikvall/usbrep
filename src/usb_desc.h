/* SPDX-License-Identifier: MIT */
/*
 * usb_desc.h - Cached binary USB descriptor parser (sysfs descriptors)
 */

#ifndef USBREP_USB_DESC_H
#define USBREP_USB_DESC_H

#include "usbrep.h"

/**
 * usbrep_parse_usb_descriptors - Parse cached binary USB descriptors in sysfs
 * @dev_node: USB device/hub node whose children already include interfaces
 *
 * Reads <dev_node->sysfs_path>/descriptors without opening /dev/bus/usb or
 * waking suspended devices. Populates bcdDevice, self_powered, remote_wakeup,
 * and per-interface endpoint descriptors.
 */
void usbrep_parse_usb_descriptors(struct usbrep_node *dev_node);

/**
 * usbrep_ep_type_str - Return human-readable USB endpoint transfer type
 * @xfer_type: 2-bit bmAttributes transfer type (0..3)
 *
 * Return: Constant string ("Control", "Isochronous", "Bulk", "Interrupt").
 */
const char *usbrep_ep_type_str(uint8_t xfer_type);

#endif /* USBREP_USB_DESC_H */
