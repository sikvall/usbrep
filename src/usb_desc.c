/* SPDX-License-Identifier: MIT */
/*
 * usb_desc.c - Parser for Linux sysfs cached binary USB descriptors
 */

#include "usb_desc.h"

#include <stdio.h>
#include <string.h>

#define USB_DESC_DEVICE		0x01
#define USB_DESC_CONFIG		0x02
#define USB_DESC_INTERFACE	0x04
#define USB_DESC_ENDPOINT	0x05
#define USB_DESC_MAX_BYTES	8192

static struct usbrep_node *find_iface(struct usbrep_node *dev_node,
				      int iface_num, int alt_setting)
{
	size_t i;

	for (i = 0; i < dev_node->nr_children; i++) {
		struct usbrep_node *c = dev_node->children[i];

		if (c->type != USBREP_NODE_USB_INTERFACE)
			continue;
		if (c->data.iface.iface_num == iface_num &&
		    c->data.iface.alt_setting == alt_setting)
			return c;
	}

	return NULL;
}

void usbrep_parse_usb_descriptors(struct usbrep_node *dev_node)
{
	char path[USBREP_PATH_MAX];
	uint8_t buf[USB_DESC_MAX_BYTES];
	FILE *fp;
	size_t len;
	size_t pos = 0;
	struct usbrep_node *cur_iface = NULL;

	if (!dev_node || !dev_node->sysfs_path[0])
		return;

	if (snprintf(path, sizeof(path), "%s/descriptors",
		     dev_node->sysfs_path) >= (int)sizeof(path))
		return;

	fp = fopen(path, "rb");
	if (!fp)
		return;

	len = fread(buf, 1, sizeof(buf), fp);
	fclose(fp);

	while (pos + 2 <= len) {
		uint8_t dlen = buf[pos];
		uint8_t dtype = buf[pos + 1];

		if (dlen < 2 || pos + dlen > len)
			break;

		if (dtype == USB_DESC_DEVICE && dlen >= 18) {
			dev_node->data.usb.bcd_device =
				(uint16_t)(buf[pos + 12] |
					   ((uint16_t)buf[pos + 13] << 8));
		} else if (dtype == USB_DESC_CONFIG && dlen >= 9) {
			uint8_t attr = buf[pos + 7];

			dev_node->data.usb.self_powered = (attr & 0x40) != 0;
			dev_node->data.usb.remote_wakeup = (attr & 0x20) != 0;
		} else if (dtype == USB_DESC_INTERFACE && dlen >= 9) {
			cur_iface = find_iface(dev_node,
					       buf[pos + 2], buf[pos + 3]);
		} else if (dtype == USB_DESC_ENDPOINT && dlen >= 7 &&
			   cur_iface) {
			struct usbrep_iface_info *ifp = &cur_iface->data.iface;

			if (ifp->nr_endpoints < USBREP_MAX_ENDPOINTS) {
				struct usbrep_endpoint_info *ep;

				uint16_t raw_mp =
					(uint16_t)(buf[pos + 4] |
						   ((uint16_t)buf[pos + 5]
						    << 8));

				ep = &ifp->endpoints[ifp->nr_endpoints++];
				ep->address = buf[pos + 2];
				ep->xfer_type = buf[pos + 3] & 0x03;
				ep->max_packet = raw_mp & 0x07ffu;
				ep->interval = buf[pos + 6];
			}
		}

		pos += dlen;
	}
}

const char *usbrep_ep_type_str(uint8_t xfer_type)
{
	switch (xfer_type & 0x03) {
	case 0: return "Control";
	case 1: return "Isochronous";
	case 2: return "Bulk";
	case 3: return "Interrupt";
	default: return "Unknown";
	}
}
