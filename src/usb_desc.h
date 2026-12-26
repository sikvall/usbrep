/* SPDX-License-Identifier: MIT */
/*
 * usb_desc.h - Cached binary USB descriptor parser (sysfs descriptors)
 */

#ifndef USBREP_USB_DESC_H
#define USBREP_USB_DESC_H

#include "usbrep.h"

#include <stddef.h>
#include <stdint.h>

/**
 * usbrep_parse_usb_descriptor_buf - Parse a cached USB descriptor blob
 * @dev_node: USB device/hub node whose children already include interfaces
 * @buf:      Raw bytes from sysfs "descriptors"
 * @len:      Number of valid bytes in @buf
 *
 * Populates bcdDevice, Self-Powered, Remote Wakeup, IAD associations,
 * per-interface endpoints, SuperSpeed companions, and HID/CDC/Audio/UVC
 * class-specific summaries.
 */
void usbrep_parse_usb_descriptor_buf(struct usbrep_node *dev_node,
				     const uint8_t *buf, size_t len);

/**
 * usbrep_parse_bos_descriptor_buf - Parse a cached BOS descriptor blob
 * @info: USB node payload to populate
 * @buf:  Raw bytes from sysfs "bos_descriptors"
 * @len:  Number of valid bytes in @buf
 *
 * Decodes USB 2.0 Extension, SuperSpeed, SuperSpeedPlus, Container ID,
 * Platform, and Billboard device capabilities into @info->bos_summary.
 */
void usbrep_parse_bos_descriptor_buf(struct usbrep_usb_info *info,
				     const uint8_t *buf, size_t len);

/**
 * usbrep_parse_usb_descriptors - Parse cached binary USB descriptors in sysfs
 * @dev_node: USB device/hub node whose children already include interfaces
 *
 * Reads <dev_node->sysfs_path>/descriptors and bos_descriptors without
 * opening /dev/bus/usb or waking suspended devices.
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
