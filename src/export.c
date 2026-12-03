/* SPDX-License-Identifier: MIT */
/*
 * export.c - Plain-text report writer for usbrep
 */

#include "export.h"
#include "usb_desc.h"
#include "version.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void write_indent(FILE *fp, int depth)
{
	int i;

	for (i = 0; i < depth; i++)
		fputs("  ", fp);
}

static void export_node_details(FILE *fp, const struct usbrep_node *node,
				int depth)
{
	size_t i;

	switch (node->type) {
	case USBREP_NODE_USB_BUS:
	case USBREP_NODE_USB_HUB:
	case USBREP_NODE_USB_DEVICE: {
		const struct usbrep_usb_info *u = &node->data.usb;
		char spd[USBREP_STR_MED];

		usbrep_speed_str(u->speed, spd, sizeof(spd));
		write_indent(fp, depth + 1);
		fprintf(fp, "VID:PID=%04x:%04x bcd=%x.%02x USB=%s Speed=%s\n",
			u->vid, u->pid, (u->bcd_device >> 8) & 0xffu,
			u->bcd_device & 0xffu, u->version, spd);
		if (u->max_power[0] || u->downstream_ma > 0) {
			write_indent(fp, depth + 1);
			fprintf(fp, "Power=%s Downstream=%dmA %s%s\n",
				u->max_power[0] ? u->max_power : "n/a",
				u->downstream_ma,
				u->self_powered ?
					"Self-Powered" : "Bus-Powered",
				u->remote_wakeup ? " RemoteWakeup" : "");
		}
		break;
	}
	case USBREP_NODE_USB_INTERFACE: {
		const struct usbrep_iface_info *ifp = &node->data.iface;

		if (ifp->dev_nodes[0]) {
			write_indent(fp, depth + 1);
			fprintf(fp, "OS Devices: %s\n", ifp->dev_nodes);
		}
		for (i = 0; i < ifp->nr_endpoints; i++) {
			const struct usbrep_endpoint_info *ep =
				&ifp->endpoints[i];

			write_indent(fp, depth + 1);
			fprintf(fp, "EP 0x%02x %s %-11s MaxPkt=%u Int=%u\n",
				ep->address,
				(ep->address & 0x80) ? "IN " : "OUT",
				usbrep_ep_type_str(ep->xfer_type),
				ep->max_packet, ep->interval);
		}
		break;
	}
	case USBREP_NODE_TYPEC_PORT: {
		const struct usbrep_typec_port_info *p = &node->data.typec_port;

		write_indent(fp, depth + 1);
		fprintf(fp, "Roles: data=%s power=%s mode=%s vconn=%s\n",
			p->data_role, p->power_role, p->power_op_mode,
			p->vconn_source);
		if (p->connected_usb[0]) {
			write_indent(fp, depth + 1);
			fprintf(fp, "Connected USB: %s\n", p->connected_usb);
		}
		if (p->psy_name[0]) {
			write_indent(fp, depth + 1);
			fprintf(fp, "Supply=%s Status=%s %.2fV %.2fA %.2fW\n",
				p->psy_name, p->psy_status,
				p->voltage_now_uv / 1000000.0,
				p->signed_current_ua / 1000000.0,
				p->power_watts);
		}
		break;
	}
	case USBREP_NODE_TYPEC_CABLE: {
		const struct usbrep_cable_info *c = &node->data.cable;

		write_indent(fp, depth + 1);
		fprintf(fp, "Cable=%s Plug=%s Power=%s Speed=%s\n",
			c->cable_type, c->plug_type, c->max_wattage,
			c->speed_rating);
		break;
	}
	default:
		break;
	}
}

static void export_node_recursive(FILE *fp, const struct usbrep_node *node,
				  int depth)
{
	size_t i;

	write_indent(fp, depth);
	fprintf(fp, "- %s%s\n", node->label,
		node->state == USBREP_STATE_DISCONNECTED ? " [unplugged]" : "");
	export_node_details(fp, node, depth);

	for (i = 0; i < node->nr_children; i++)
		export_node_recursive(fp, node->children[i], depth + 1);
}

int usbrep_export_report(const struct usbrep_tree *tree,
			 char *out_path, size_t path_len)
{
	time_t now;
	struct tm tm_now;
	FILE *fp;
	size_t i;

	if (!tree || !tree->root || !out_path || path_len == 0)
		return -EINVAL;

	now = time(NULL);
	if (!localtime_r(&now, &tm_now))
		return -errno;

	snprintf(out_path, path_len,
		 "usbrep-report-%04d%02d%02d-%02d%02d%02d.txt",
		 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
		 tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

	fp = fopen(out_path, "w");
	if (!fp)
		return -errno;

	fprintf(fp, "%s %s report (built %s)\n",
		USBREP_NAME, USBREP_VERSION, USBREP_BUILD_DATE);
	fprintf(fp, "Author: %s\n", USBREP_AUTHOR);
	fprintf(fp, "Generated: %04d-%02d-%02d %02d:%02d:%02d\n\n",
		tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
		tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

	for (i = 0; i < tree->root->nr_children; i++)
		export_node_recursive(fp, tree->root->children[i], 0);

	fclose(fp);
	return 0;
}
