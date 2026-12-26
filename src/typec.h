/* SPDX-License-Identifier: MIT */
/*
 * typec.h - Testable USB Type-C / PD helpers exported by typec.c
 */

#ifndef USBREP_TYPEC_H
#define USBREP_TYPEC_H

#include "usbrep.h"

#include <stdbool.h>
#include <stddef.h>

/**
 * usbrep_svid_name - Return a known Alternate Mode SVID name, if any
 * @svid: Hex SVID string from sysfs (e.g. "ff01", "17ef")
 *
 * Standard AltModes are named directly. Other SVIDs fall back to the USB
 * vendor name from usb.ids when that database is installed.
 *
 * Return: Static or thread-unsafe lookup buffer; copy before reuse. NULL if
 * unknown.
 */
const char *usbrep_svid_name(const char *svid);

/**
 * usbrep_decode_cable_vdo - Decode USB-PD E-Marker identity VDOs in place
 * @c: Cable info with raw identity VDOs already populated
 */
void usbrep_decode_cable_vdo(struct usbrep_cable_info *c);

/**
 * usbrep_format_pdo_label - Format a PDO tree label from parsed sysfs fields
 * @p:   Parsed Power Delivery Object
 * @buf: Destination buffer
 * @len: Size of @buf in bytes
 *
 * When firmware reports current without a usable voltage, the label states
 * that the voltage is missing instead of omitting it.
 */
void usbrep_format_pdo_label(const struct usbrep_pdo_info *p,
			     char *buf, size_t len);

/**
 * usbrep_is_usb_hub_port_name - True for sysfs USB hub port link names
 * @name: Directory entry under a Type-C port (e.g. "usb3-port5", "usb4_port1")
 *
 * Return: true for "usbN-portM" and "usbN_portM" names.
 */
bool usbrep_is_usb_hub_port_name(const char *name);

#endif /* USBREP_TYPEC_H */
