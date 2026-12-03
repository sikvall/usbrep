/* SPDX-License-Identifier: MIT */
/*
 * usb_bus.c - Linux /sys/bus/usb/devices bus, hub, device, and interface scan
 */

#include "devnodes.h"
#include "sysfs_util.h"
#include "usb_desc.h"
#include "usb_ids.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_child_usb_device_name(const char *parent_id, const char *name)
{
	char prefix[USBREP_STR_SHORT];
	size_t plen;

	if (strchr(name, ':') != NULL)
		return false;

	if (strncmp(parent_id, "usb", 3) == 0)
		snprintf(prefix, sizeof(prefix), "%s-", parent_id + 3);
	else
		snprintf(prefix, sizeof(prefix), "%s.", parent_id);

	plen = strlen(prefix);
	if (strncmp(name, prefix, plen) != 0)
		return false;

	return strchr(name + plen, '.') == NULL &&
	       isdigit((unsigned char)name[plen]);
}

static bool is_child_usb_iface_name(const char *parent_id, const char *name)
{
	size_t plen;

	if (strncmp(parent_id, "usb", 3) == 0) {
		char prefix[USBREP_STR_SHORT];

		snprintf(prefix, sizeof(prefix), "%s-0:", parent_id + 3);
		return strncmp(name, prefix, strlen(prefix)) == 0;
	}

	plen = strlen(parent_id);
	return strncmp(name, parent_id, plen) == 0 && name[plen] == ':';
}

static void scan_usb_interface(struct usbrep_node *dev_node,
			       const char *iface_id, const char *iface_dir)
{
	struct usbrep_node *iface;
	struct usbrep_iface_info *info;
	uint32_t hex;

	iface = node_create(USBREP_NODE_USB_INTERFACE, iface_id, iface_dir);
	if (!iface)
		return;

	info = &iface->data.iface;
	sysfs_read_int(iface_dir, "bInterfaceNumber", &info->iface_num);
	sysfs_read_int(iface_dir, "bAlternateSetting", &info->alt_setting);
	sysfs_read_int(iface_dir, "bNumEndpoints", &info->num_endpoints);

	if (sysfs_read_hex32(iface_dir, "bInterfaceClass", &hex))
		info->iface_class = (uint8_t)hex;
	if (sysfs_read_hex32(iface_dir, "bInterfaceSubClass", &hex))
		info->iface_subclass = (uint8_t)hex;
	if (sysfs_read_hex32(iface_dir, "bInterfaceProtocol", &hex))
		info->iface_protocol = (uint8_t)hex;

	sysfs_read_link_base(iface_dir, "driver",
			     info->driver, sizeof(info->driver));
	sysfs_read_str(iface_dir, "interface",
		       info->description, sizeof(info->description));
	usbrep_find_iface_devnodes(iface_dir, info->dev_nodes,
				   sizeof(info->dev_nodes));

	snprintf(iface->label, sizeof(iface->label),
		 "If %d: %.48s%s%.24s%s%s%.64s%s",
		 info->iface_num,
		 usbrep_usb_class_str(info->iface_class),
		 info->driver[0] ? " [" : "",
		 info->driver,
		 info->driver[0] ? "]" : "",
		 info->dev_nodes[0] ? " (" : "",
		 info->dev_nodes,
		 info->dev_nodes[0] ? ")" : "");

	if (node_add_child(dev_node, iface) != 0)
		node_free_recursive(iface);
}

static struct usbrep_node *scan_usb_device_dir(struct usbrep_tree *tree,
					       const char *dev_id,
					       const char *dev_dir,
					       bool is_root_hub)
{
	struct usbrep_node *node;
	struct usbrep_usb_info *info;
	enum usbrep_node_type type;
	uint32_t hex = 0;
	const char *display_name;
	DIR *dir;
	struct dirent *ent;

	node = node_create(USBREP_NODE_USB_DEVICE, dev_id, dev_dir);
	if (!node)
		return NULL;

	info = &node->data.usb;
	sysfs_read_int(dev_dir, "busnum", &info->busnum);
	sysfs_read_int(dev_dir, "devnum", &info->devnum);
	sysfs_read_int(dev_dir, "maxchild", &info->max_children);
	sysfs_read_int(dev_dir, "bNumInterfaces", &info->num_interfaces);

	if (sysfs_read_hex32(dev_dir, "idVendor", &hex))
		info->vid = (uint16_t)hex;
	if (sysfs_read_hex32(dev_dir, "idProduct", &hex))
		info->pid = (uint16_t)hex;
	if (sysfs_read_hex32(dev_dir, "bDeviceClass", &hex))
		info->dev_class = (uint8_t)hex;
	if (sysfs_read_hex32(dev_dir, "bDeviceSubClass", &hex))
		info->dev_subclass = (uint8_t)hex;
	if (sysfs_read_hex32(dev_dir, "bDeviceProtocol", &hex))
		info->dev_protocol = (uint8_t)hex;

	sysfs_read_str(dev_dir, "speed", info->speed, sizeof(info->speed));
	sysfs_read_str(dev_dir, "version",
		       info->version, sizeof(info->version));
	sysfs_read_str(dev_dir, "bMaxPower",
		       info->max_power, sizeof(info->max_power));
	if (info->max_power[0])
		info->max_power_ma = atoi(info->max_power);
	sysfs_read_str(dev_dir, "removable",
		       info->removable, sizeof(info->removable));
	sysfs_read_int(dev_dir, "rx_lanes", &info->rx_lanes);
	sysfs_read_int(dev_dir, "tx_lanes", &info->tx_lanes);
	{
		char ltm[16];

		if (sysfs_read_str(dev_dir, "ltm_capable", ltm, sizeof(ltm)))
			info->ltm_capable = (strcmp(ltm, "yes") == 0);
	}
	sysfs_read_long(dev_dir, "power/connected_duration",
			&info->connected_ms);
	sysfs_read_long(dev_dir, "power/active_duration", &info->active_ms);
	sysfs_read_str(dev_dir, "manufacturer",
		       info->manufacturer, sizeof(info->manufacturer));
	sysfs_read_str(dev_dir, "product",
		       info->product, sizeof(info->product));
	sysfs_read_str(dev_dir, "serial", info->serial, sizeof(info->serial));
	sysfs_read_str(dev_dir, "power/runtime_status",
		       info->power_state, sizeof(info->power_state));
	sysfs_read_str(dev_dir, "power/control",
		       info->power_control, sizeof(info->power_control));
	sysfs_read_link_base(dev_dir, "driver",
			     info->driver, sizeof(info->driver));

	usb_ids_lookup(info->vid, info->pid,
		       info->db_vendor, sizeof(info->db_vendor),
		       info->db_product, sizeof(info->db_product));

	if (is_root_hub) {
		type = USBREP_NODE_USB_BUS;
		tree->nr_usb_buses++;
	} else if (info->dev_class == 0x09 || info->max_children > 0) {
		type = USBREP_NODE_USB_HUB;
		tree->nr_usb_devices++;
	} else {
		type = USBREP_NODE_USB_DEVICE;
		tree->nr_usb_devices++;
	}
	node->type = type;

	/* Expand buses and hubs by default; keep device interfaces folded */
	node->expanded = (type == USBREP_NODE_USB_BUS ||
			  type == USBREP_NODE_USB_HUB);

	display_name = info->product[0] ? info->product :
		       info->db_product[0] ? info->db_product :
		       info->manufacturer[0] ? info->manufacturer :
		       info->db_vendor[0] ? info->db_vendor :
		       usbrep_usb_class_str(info->dev_class);

	if (is_root_hub) {
		snprintf(node->label, sizeof(node->label),
			 "Bus %02d (%s)  %s  [%sM]",
			 info->busnum, dev_id, display_name,
			 info->speed[0] ? info->speed : "?");
	} else {
		snprintf(node->label, sizeof(node->label),
			 "%s  %s  [%04x:%04x] (%sM)",
			 dev_id, display_name, info->vid, info->pid,
			 info->speed[0] ? info->speed : "?");
	}

	dir = opendir(dev_dir);
	if (!dir)
		return node;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];

		if (ent->d_name[0] == '.')
			continue;
		if (snprintf(sub, sizeof(sub), "%s/%s",
			     dev_dir, ent->d_name) >= (int)sizeof(sub))
			continue;
		if (!sysfs_is_dir(sub))
			continue;

		if (is_child_usb_device_name(dev_id, ent->d_name)) {
			struct usbrep_node *child;

			child = scan_usb_device_dir(tree, ent->d_name,
						    sub, false);
			if (child) {
				info->downstream_ma +=
					child->data.usb.max_power_ma +
					child->data.usb.downstream_ma;
				if (node_add_child(node, child) != 0)
					node_free_recursive(child);
			}
		} else if (!is_root_hub &&
			   is_child_usb_iface_name(dev_id, ent->d_name)) {
			scan_usb_interface(node, ent->d_name, sub);
		}
	}

	closedir(dir);
	node_sort_children(node);
	usbrep_parse_usb_descriptors(node);
	return node;
}

void scan_usb_bus_group(struct usbrep_tree *tree, struct usbrep_node *group)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(SYSFS_USB_ROOT);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char bus_dir[USBREP_PATH_MAX];
		struct usbrep_node *bus;

		if (strncmp(ent->d_name, "usb", 3) != 0)
			continue;
		if (!isdigit((unsigned char)ent->d_name[3]))
			continue;

		if (snprintf(bus_dir, sizeof(bus_dir), "%s/%s",
			     SYSFS_USB_ROOT,
			     ent->d_name) >= (int)sizeof(bus_dir))
			continue;

		bus = scan_usb_device_dir(tree, ent->d_name, bus_dir, true);
		if (bus && node_add_child(group, bus) != 0)
			node_free_recursive(bus);
	}

	closedir(dir);
	node_sort_children(group);
}
