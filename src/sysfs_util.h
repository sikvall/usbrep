/* SPDX-License-Identifier: MIT */
/*
 * sysfs_util.h - Internal sysfs I/O and tree-node helpers shared by scanners
 */

#ifndef USBREP_SYSFS_UTIL_H
#define USBREP_SYSFS_UTIL_H

#include "usbrep.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SYSFS_USB_ROOT		"/sys/bus/usb/devices"
#define SYSFS_TYPEC_ROOT	"/sys/class/typec"
#define SYSFS_PSY_ROOT		"/sys/class/power_supply"
#define SYSFS_USB4_ROOT		"/sys/bus/thunderbolt/devices"

/* Low-level sysfs attribute readers */
bool sysfs_read_str(const char *dir, const char *attr, char *buf, size_t len);
bool sysfs_read_long(const char *dir, const char *attr, long *out);
bool sysfs_read_int(const char *dir, const char *attr, int *out);
bool sysfs_read_hex32(const char *dir, const char *attr, uint32_t *out);
bool sysfs_read_link_base(const char *dir, const char *attr,
			  char *buf, size_t len);
bool sysfs_is_dir(const char *path);

/* Tree node allocation, child management, and natural sorting */
struct usbrep_node *node_create(enum usbrep_node_type type,
				const char *id, const char *sysfs_path);
int node_add_child(struct usbrep_node *parent, struct usbrep_node *child);
void node_sort_children(struct usbrep_node *parent);
void node_free_recursive(struct usbrep_node *node);

/* Subsystem group scanners called by tree.c */
void scan_typec_group(struct usbrep_tree *tree, struct usbrep_node *group);
void scan_power_group(struct usbrep_tree *tree, struct usbrep_node *group);
void scan_usb_bus_group(struct usbrep_tree *tree, struct usbrep_node *group);
void scan_usb4_group(struct usbrep_tree *tree, struct usbrep_node *group);

/* Live 1s telemetry refresher for power_supply / extcon nodes */
bool refresh_power_node(struct usbrep_node *node);

#endif /* USBREP_SYSFS_UTIL_H */
