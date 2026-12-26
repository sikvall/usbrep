/* SPDX-License-Identifier: MIT */
/*
 * export.c - Plain-text and JSON report writers for usbrep
 */

#include "export.h"
#include "usb_desc.h"
#include "version.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DUMP_MAX_DEPTH		32

static void write_indent(FILE *fp, int depth)
{
	int i;

	for (i = 0; i < depth; i++)
		fputc(' ', fp);
}

static void write_detail(FILE *fp, const char *prefix, int indent,
			 const char *fmt, ...)
{
	va_list ap;

	if (prefix && prefix[0])
		fputs(prefix, fp);
	else
		write_indent(fp, indent);
	va_start(ap, fmt);
	vfprintf(fp, fmt, ap);
	va_end(ap);
}

static void write_node_details(FILE *fp, const struct usbrep_node *node,
			       const char *prefix, int indent)
{
	size_t i;

	if (!fp || !node)
		return;

	switch (node->type) {
	case USBREP_NODE_USB_BUS:
	case USBREP_NODE_USB_HUB:
	case USBREP_NODE_USB_DEVICE: {
		const struct usbrep_usb_info *u = &node->data.usb;
		char spd[USBREP_STR_MED];

		usbrep_speed_str(u->speed, spd, sizeof(spd));
		write_detail(fp, prefix, indent,
			     "VID:PID=%04x:%04x bcd=%x.%02x USB=%s Speed=%s\n",
			     u->vid, u->pid, (u->bcd_device >> 8) & 0xffu,
			     u->bcd_device & 0xffu, u->version, spd);
		if (u->manufacturer[0] || u->product[0] || u->serial[0]) {
			write_detail(fp, prefix, indent,
				     "Manufacturer=%s Product=%s Serial=%s\n",
				     u->manufacturer[0] ? u->manufacturer : "-",
				     u->product[0] ? u->product : "-",
				     u->serial[0] ? u->serial : "-");
		}
		if (u->max_power[0] || u->downstream_ma > 0) {
			write_detail(fp, prefix, indent,
				     "Power=%s Downstream=%dmA %s%s\n",
				     u->max_power[0] ? u->max_power : "n/a",
				     u->downstream_ma,
				     u->self_powered ?
					     "Self-Powered" : "Bus-Powered",
				     u->remote_wakeup ? " RemoteWakeup" : "");
		}
		if (u->driver[0])
			write_detail(fp, prefix, indent, "Driver=%s\n", u->driver);
		if (u->associations[0])
			write_detail(fp, prefix, indent, "Associations=%s\n",
				     u->associations);
		if (u->bos_summary[0])
			write_detail(fp, prefix, indent, "BOS=%s\n", u->bos_summary);
		break;
	}
	case USBREP_NODE_USB_INTERFACE: {
		const struct usbrep_iface_info *ifp = &node->data.iface;

		write_detail(fp, prefix, indent,
			     "Class=0x%02x/0x%02x/0x%02x Driver=%s\n",
			     ifp->iface_class, ifp->iface_subclass,
			     ifp->iface_protocol,
			     ifp->driver[0] ? ifp->driver : "-");
		if (ifp->dev_nodes[0])
			write_detail(fp, prefix, indent, "OS Devices: %s\n",
				     ifp->dev_nodes);
		if (ifp->class_detail[0])
			write_detail(fp, prefix, indent, "Class Detail: %s\n",
				     ifp->class_detail);
		for (i = 0; i < ifp->nr_endpoints; i++) {
			const struct usbrep_endpoint_info *ep =
				&ifp->endpoints[i];

			write_detail(fp, prefix, indent,
				     "EP 0x%02x %s %-11s MaxPkt=%u Int=%u\n",
				     ep->address,
				     (ep->address & 0x80) ? "IN " : "OUT",
				     usbrep_ep_type_str(ep->xfer_type),
				     ep->max_packet, ep->interval);
		}
		break;
	}
	case USBREP_NODE_TYPEC_PORT: {
		const struct usbrep_typec_port_info *p = &node->data.typec_port;

		write_detail(fp, prefix, indent,
			     "Roles: data=%s power=%s mode=%s vconn=%s\n",
			     p->data_role, p->power_role, p->power_op_mode,
			     p->vconn_source);
		if (p->location[0])
			write_detail(fp, prefix, indent, "Location: %s\n", p->location);
		if (p->linked_usb_ports[0])
			write_detail(fp, prefix, indent, "USB Bus Ports: %s\n",
				     p->linked_usb_ports);
		if (p->connected_usb[0])
			write_detail(fp, prefix, indent, "Connected USB: %s\n",
				     p->connected_usb);
		if (p->psy_name[0]) {
			write_detail(fp, prefix, indent,
				     "Supply=%s Status=%s %.2fV %.2fA %.2fW\n",
				     p->psy_name, p->psy_status,
				     p->voltage_now_uv / 1000000.0,
				     p->signed_current_ua / 1000000.0,
				     p->power_watts);
		}
		break;
	}
	case USBREP_NODE_TYPEC_CABLE: {
		const struct usbrep_cable_info *c = &node->data.cable;

		write_detail(fp, prefix, indent, "Cable=%s Plug=%s Power=%s Speed=%s\n",
			     c->cable_type, c->plug_type, c->max_wattage,
			     c->speed_rating);
		if (c->has_identity) {
			write_detail(fp, prefix, indent,
				     "E-Marker=%04x:%04x %s %s\n",
				     c->chip_vid, c->chip_pid,
				     c->chip_vendor, c->product_type_str);
		}
		break;
	}
	case USBREP_NODE_TYPEC_PARTNER: {
		const struct usbrep_partner_info *p = &node->data.partner;

		write_detail(fp, prefix, indent, "PD=%s rev=%s accessory=%s\n",
			     p->supports_pd[0] ? p->supports_pd : "unknown",
			     p->pd_rev[0] ? p->pd_rev : "unknown",
			     p->accessory_mode[0] ? p->accessory_mode : "-");
		if (p->has_identity) {
			write_detail(fp, prefix, indent, "Identity=%04x:%04x %s %s\n",
				     p->vid, p->pid, p->vendor_name,
				     p->product_name);
		}
		break;
	}
	case USBREP_NODE_TYPEC_PDO: {
		const struct usbrep_pdo_info *p = &node->data.pdo;

		if (p->voltage_mv > 0) {
			write_detail(fp, prefix, indent, "PDO %s %s %d mV %d mA\n",
				     p->direction, p->pdo_type, p->voltage_mv,
				     p->current_ma);
		} else if (p->max_voltage_mv > 0) {
			write_detail(fp, prefix, indent,
				     "PDO %s %s %d-%d mV %d mA %d mW\n",
				     p->direction, p->pdo_type,
				     p->min_voltage_mv, p->max_voltage_mv,
				     p->current_ma, p->power_mw);
		} else {
			write_detail(fp, prefix, indent,
				     "PDO %s %s voltage n/a %d mA\n",
				     p->direction, p->pdo_type, p->current_ma);
		}
		break;
	}
	case USBREP_NODE_TYPEC_ALTMODE: {
		const struct usbrep_altmode_info *am = &node->data.altmode;

		write_detail(fp, prefix, indent, "SVID=%s mode=%s active=%s %s\n",
			     am->svid, am->mode, am->active,
			     am->decoded_vdo[0] ? am->decoded_vdo : am->vdo);
		break;
	}
	case USBREP_NODE_USB4_DOMAIN: {
		const struct usbrep_usb4_info *u = &node->data.usb4;

		write_detail(fp, prefix, indent,
			     "Security=%s IOMMU_DMA=%s deauthorization=%s\n",
			     u->security[0] ? u->security : "unknown",
			     u->iommu_dma_protection > 0 ? "on" :
			     (u->iommu_dma_protection == 0 ? "off" : "n/a"),
			     u->deauthorization > 0 ? "yes" :
			     (u->deauthorization == 0 ? "no" : "n/a"));
		break;
	}
	case USBREP_NODE_USB4_ROUTER:
	case USBREP_NODE_USB4_RETIMER: {
		const struct usbrep_usb4_info *u = &node->data.usb4;

		write_detail(fp, prefix, indent,
			     "USB4 %04x:%04x gen=%d nvm=%s rx=%s tx=%s\n",
			     u->vendor_id, u->device_id, u->generation,
			     u->nvm_version[0] ? u->nvm_version : "-",
			     u->rx_speed[0] ? u->rx_speed : "-",
			     u->tx_speed[0] ? u->tx_speed : "-");
		break;
	}
	case USBREP_NODE_POWER_SUPPLY: {
		const struct usbrep_psy_info *p = &node->data.psy;

		write_detail(fp, prefix, indent,
			     "Supply type=%s status=%s online=%s %.2fV %.2fA %.2fW\n",
			     p->psy_type, p->status[0] ? p->status : "-",
			     p->online ? "yes" : "no",
			     p->voltage_now_uv / 1000000.0,
			     p->current_now_ua / 1000000.0, p->power_watts);
		if (p->capacity >= 0)
			write_detail(fp, prefix, indent, "Capacity=%d%% cycles=%d\n",
				     p->capacity, p->cycle_count);
		break;
	}
	case USBREP_NODE_EXTCON: {
		const struct usbrep_extcon_info *e = &node->data.extcon;

		write_detail(fp, prefix, indent, "Extcon=%s cables=%s\n", e->name,
			     e->active_cables[0] ? e->active_cables : "(none)");
		break;
	}
	default:
		break;
	}
}

void usbrep_write_node_details(FILE *fp, const struct usbrep_node *node,
			       int indent)
{
	write_node_details(fp, node, NULL, indent);
}

static void dump_prefix(int depth, bool is_last, uint32_t branch_mask,
			char *buf, size_t len)
{
	size_t pos = 0;
	int d;

	buf[0] = '\0';
	for (d = 0; d < depth; d++) {
		const char *seg;
		int n;

		if (d + 1 == depth)
			seg = is_last ? "└── " : "├── ";
		else if (d < DUMP_MAX_DEPTH && (branch_mask & (1u << d)))
			seg = "│   ";
		else
			seg = "    ";

		n = snprintf(buf + pos, len - pos, "%s", seg);
		if (n < 0 || (size_t)n >= len - pos)
			break;
		pos += (size_t)n;
	}
}

static void dump_detail_prefix(int depth, bool is_last, uint32_t branch_mask,
			       char *buf, size_t len)
{
	size_t pos = 0;
	int d;
	uint32_t mask = branch_mask;

	if (depth > 0 && depth <= DUMP_MAX_DEPTH && !is_last)
		mask |= (1u << (depth - 1));

	buf[0] = '\0';
	for (d = 0; d <= depth; d++) {
		const char *seg;
		int n;

		if (d < DUMP_MAX_DEPTH && (mask & (1u << d)))
			seg = "│   ";
		else
			seg = "    ";

		n = snprintf(buf + pos, len - pos, "%s", seg);
		if (n < 0 || (size_t)n >= len - pos)
			break;
		pos += (size_t)n;
	}
}

static void dump_text_recursive(FILE *fp, const struct usbrep_node *node,
				int depth, bool is_last, uint32_t branch_mask)
{
	char prefix[256];
	char detail_prefix[256];
	size_t i;
	uint32_t child_mask;
	int detail_indent;

	dump_prefix(depth, is_last, branch_mask, prefix, sizeof(prefix));
	fprintf(fp, "%s%s%s\n", prefix, node->label,
		node->state == USBREP_STATE_DISCONNECTED ? " [unplugged]" : "");

	dump_detail_prefix(depth, is_last, branch_mask, detail_prefix,
			   sizeof(detail_prefix));
	detail_indent = (int)strlen(detail_prefix);
	write_node_details(fp, node, detail_prefix, detail_indent);

	child_mask = branch_mask;
	if (depth > 0 && depth <= DUMP_MAX_DEPTH && !is_last)
		child_mask |= (1u << (depth - 1));

	for (i = 0; i < node->nr_children; i++) {
		bool child_last = (i + 1 == node->nr_children);

		dump_text_recursive(fp, node->children[i], depth + 1,
				    child_last, child_mask);
	}
}

static void json_escape(FILE *fp, const char *s)
{
	fputc('"', fp);
	if (!s) {
		fputc('"', fp);
		return;
	}

	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;

		switch (c) {
		case '"':
			fputs("\\\"", fp);
			break;
		case '\\':
			fputs("\\\\", fp);
			break;
		case '\n':
			fputs("\\n", fp);
			break;
		case '\r':
			fputs("\\r", fp);
			break;
		case '\t':
			fputs("\\t", fp);
			break;
		default:
			if (c < 0x20)
				fprintf(fp, "\\u%04x", c);
			else
				fputc((int)c, fp);
			break;
		}
	}
	fputc('"', fp);
}

static void json_kv_str(FILE *fp, int indent, const char *key, const char *val,
			bool comma)
{
	write_indent(fp, indent);
	json_escape(fp, key);
	fputs(": ", fp);
	json_escape(fp, val ? val : "");
	fputs(comma ? ",\n" : "\n", fp);
}

static void json_kv_int(FILE *fp, int indent, const char *key, long val,
			bool comma)
{
	write_indent(fp, indent);
	json_escape(fp, key);
	fprintf(fp, ": %ld%s\n", val, comma ? "," : "");
}

static void json_kv_bool(FILE *fp, int indent, const char *key, bool val,
			 bool comma)
{
	write_indent(fp, indent);
	json_escape(fp, key);
	fprintf(fp, ": %s%s\n", val ? "true" : "false", comma ? "," : "");
}

static void json_node_fields(FILE *fp, const struct usbrep_node *node,
			     int indent)
{
	size_t i;

	json_kv_str(fp, indent, "id", node->id, true);
	json_kv_str(fp, indent, "type", usbrep_node_type_str(node->type), true);
	json_kv_str(fp, indent, "label", node->label, true);
	json_kv_str(fp, indent, "sysfs_path", node->sysfs_path, true);

	switch (node->type) {
	case USBREP_NODE_USB_BUS:
	case USBREP_NODE_USB_HUB:
	case USBREP_NODE_USB_DEVICE: {
		const struct usbrep_usb_info *u = &node->data.usb;

		json_kv_int(fp, indent, "vid", u->vid, true);
		json_kv_int(fp, indent, "pid", u->pid, true);
		json_kv_int(fp, indent, "bcd_device", u->bcd_device, true);
		json_kv_str(fp, indent, "manufacturer", u->manufacturer, true);
		json_kv_str(fp, indent, "product", u->product, true);
		json_kv_str(fp, indent, "serial", u->serial, true);
		json_kv_str(fp, indent, "speed", u->speed, true);
		json_kv_str(fp, indent, "usb_version", u->version, true);
		json_kv_str(fp, indent, "driver", u->driver, true);
		json_kv_bool(fp, indent, "self_powered", u->self_powered, true);
		json_kv_bool(fp, indent, "remote_wakeup", u->remote_wakeup,
			     true);
		json_kv_str(fp, indent, "associations", u->associations, true);
		json_kv_str(fp, indent, "bos", u->bos_summary, true);
		break;
	}
	case USBREP_NODE_USB_INTERFACE: {
		const struct usbrep_iface_info *ifp = &node->data.iface;

		json_kv_int(fp, indent, "interface", ifp->iface_num, true);
		json_kv_int(fp, indent, "alt_setting", ifp->alt_setting, true);
		json_kv_int(fp, indent, "class", ifp->iface_class, true);
		json_kv_str(fp, indent, "driver", ifp->driver, true);
		json_kv_str(fp, indent, "dev_nodes", ifp->dev_nodes, true);
		json_kv_str(fp, indent, "class_detail", ifp->class_detail,
			    true);
		write_indent(fp, indent);
		fputs("\"endpoints\": [", fp);
		for (i = 0; i < ifp->nr_endpoints; i++) {
			const struct usbrep_endpoint_info *ep =
				&ifp->endpoints[i];

			fprintf(fp,
				"%s{\"address\": %u, \"type\": ",
				i ? ", " : "", ep->address);
			json_escape(fp, usbrep_ep_type_str(ep->xfer_type));
			fprintf(fp, ", \"max_packet\": %u, \"interval\": %u}",
				ep->max_packet, ep->interval);
		}
		fputs("],\n", fp);
		break;
	}
	case USBREP_NODE_TYPEC_PORT: {
		const struct usbrep_typec_port_info *p = &node->data.typec_port;

		json_kv_str(fp, indent, "data_role", p->data_role, true);
		json_kv_str(fp, indent, "power_role", p->power_role, true);
		json_kv_str(fp, indent, "power_mode", p->power_op_mode, true);
		json_kv_str(fp, indent, "pd_rev", p->pd_rev, true);
		json_kv_str(fp, indent, "location", p->location, true);
		json_kv_str(fp, indent, "usb_ports", p->linked_usb_ports, true);
		json_kv_str(fp, indent, "connected_usb", p->connected_usb,
			    true);
		json_kv_int(fp, indent, "voltage_now_uv", p->voltage_now_uv,
			    true);
		json_kv_int(fp, indent, "current_now_ua", p->signed_current_ua,
			    true);
		write_indent(fp, indent);
		fprintf(fp, "\"power_watts\": %.3f,\n", p->power_watts);
		break;
	}
	case USBREP_NODE_TYPEC_PDO: {
		const struct usbrep_pdo_info *p = &node->data.pdo;

		json_kv_str(fp, indent, "direction", p->direction, true);
		json_kv_str(fp, indent, "pdo_type", p->pdo_type, true);
		json_kv_int(fp, indent, "voltage_mv", p->voltage_mv, true);
		json_kv_int(fp, indent, "min_voltage_mv", p->min_voltage_mv,
			    true);
		json_kv_int(fp, indent, "max_voltage_mv", p->max_voltage_mv,
			    true);
		json_kv_int(fp, indent, "current_ma", p->current_ma, true);
		json_kv_int(fp, indent, "power_mw", p->power_mw, true);
		break;
	}
	case USBREP_NODE_TYPEC_CABLE: {
		const struct usbrep_cable_info *c = &node->data.cable;

		json_kv_str(fp, indent, "cable_type", c->cable_type, true);
		json_kv_str(fp, indent, "plug_type", c->plug_type, true);
		json_kv_str(fp, indent, "max_wattage", c->max_wattage, true);
		json_kv_str(fp, indent, "speed_rating", c->speed_rating, true);
		json_kv_bool(fp, indent, "has_identity", c->has_identity, true);
		break;
	}
	case USBREP_NODE_TYPEC_ALTMODE: {
		const struct usbrep_altmode_info *am = &node->data.altmode;

		json_kv_str(fp, indent, "svid", am->svid, true);
		json_kv_str(fp, indent, "description", am->description, true);
		json_kv_str(fp, indent, "active", am->active, true);
		json_kv_str(fp, indent, "decoded_vdo", am->decoded_vdo, true);
		break;
	}
	case USBREP_NODE_POWER_SUPPLY: {
		const struct usbrep_psy_info *p = &node->data.psy;

		json_kv_str(fp, indent, "psy_type", p->psy_type, true);
		json_kv_str(fp, indent, "status", p->status, true);
		json_kv_bool(fp, indent, "online", p->online, true);
		json_kv_int(fp, indent, "capacity", p->capacity, true);
		write_indent(fp, indent);
		fprintf(fp, "\"power_watts\": %.3f,\n", p->power_watts);
		break;
	}
	case USBREP_NODE_USB4_DOMAIN: {
		const struct usbrep_usb4_info *u = &node->data.usb4;

		json_kv_str(fp, indent, "security", u->security, true);
		json_kv_int(fp, indent, "iommu_dma_protection",
			    u->iommu_dma_protection, true);
		json_kv_int(fp, indent, "deauthorization",
			    u->deauthorization, true);
		break;
	}
	case USBREP_NODE_USB4_ROUTER:
	case USBREP_NODE_USB4_RETIMER: {
		const struct usbrep_usb4_info *u = &node->data.usb4;

		json_kv_int(fp, indent, "vid", u->vendor_id, true);
		json_kv_int(fp, indent, "pid", u->device_id, true);
		json_kv_int(fp, indent, "generation", u->generation, true);
		json_kv_str(fp, indent, "vendor_name", u->vendor_name, true);
		json_kv_str(fp, indent, "device_name", u->device_name, true);
		json_kv_str(fp, indent, "nvm_version", u->nvm_version, true);
		json_kv_int(fp, indent, "authorized", u->authorized, true);
		break;
	}
	default:
		break;
	}
}

static void json_node(FILE *fp, const struct usbrep_node *node, int indent)
{
	size_t i;

	write_indent(fp, indent);
	fputs("{\n", fp);
	json_node_fields(fp, node, indent + 2);
	write_indent(fp, indent + 2);
	fputs("\"children\": [", fp);
	if (node->nr_children > 0)
		fputc('\n', fp);
	for (i = 0; i < node->nr_children; i++) {
		json_node(fp, node->children[i], indent + 4);
		if (i + 1 < node->nr_children)
			fputs(",\n", fp);
		else
			fputc('\n', fp);
	}
	if (node->nr_children > 0)
		write_indent(fp, indent + 2);
	fputs("]\n", fp);
	write_indent(fp, indent);
	fputc('}', fp);
}

static void write_text_report(FILE *fp, const struct usbrep_tree *tree)
{
	time_t now = time(NULL);
	struct tm tm_now;
	size_t i;

	if (!localtime_r(&now, &tm_now))
		memset(&tm_now, 0, sizeof(tm_now));

	fprintf(fp, "%s %s report (built %s)\n",
		USBREP_NAME, USBREP_VERSION, USBREP_BUILD_DATE);
	fprintf(fp, "Author: %s\n", USBREP_AUTHOR);
	fprintf(fp, "Generated: %04d-%02d-%02d %02d:%02d:%02d\n\n",
		tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
		tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

	for (i = 0; i < tree->root->nr_children; i++) {
		bool is_last = (i + 1 == tree->root->nr_children);

		dump_text_recursive(fp, tree->root->children[i], 0, is_last, 0);
	}
}

static void write_json_report(FILE *fp, const struct usbrep_tree *tree)
{
	size_t i;

	fputs("{\n", fp);
	json_kv_str(fp, 2, "name", USBREP_NAME, true);
	json_kv_str(fp, 2, "version", USBREP_VERSION, true);
	json_kv_int(fp, 2, "typec_ports", (long)tree->nr_typec_ports, true);
	json_kv_int(fp, 2, "cables", (long)tree->nr_cables, true);
	json_kv_int(fp, 2, "usb_buses", (long)tree->nr_usb_buses, true);
	json_kv_int(fp, 2, "usb_devices", (long)tree->nr_usb_devices, true);
	fputs("  \"tree\": [\n", fp);
	for (i = 0; i < tree->root->nr_children; i++) {
		json_node(fp, tree->root->children[i], 4);
		if (i + 1 < tree->root->nr_children)
			fputs(",\n", fp);
		else
			fputc('\n', fp);
	}
	fputs("  ]\n}\n", fp);
}

void usbrep_tree_dump_text(const struct usbrep_tree *tree)
{
	if (!tree || !tree->root)
		return;

	write_text_report(stdout, tree);
}

void usbrep_tree_dump_json(const struct usbrep_tree *tree)
{
	if (!tree || !tree->root)
		return;

	write_json_report(stdout, tree);
}

void usbrep_node_dump_text(const struct usbrep_node *node)
{
	if (!node)
		return;

	dump_text_recursive(stdout, node, 0, true, 0);
}

void usbrep_node_dump_json(const struct usbrep_node *node)
{
	if (!node)
		return;

	fputs("{\n", stdout);
	json_kv_str(stdout, 2, "name", USBREP_NAME, true);
	json_kv_str(stdout, 2, "version", USBREP_VERSION, true);
	fputs("  \"node\":\n", stdout);
	json_node(stdout, node, 2);
	fputs("\n}\n", stdout);
}

static void write_compact_json_from_tmp(FILE *tmp, FILE *out)
{
	int ch;
	bool skip_ws = false;

	rewind(tmp);
	while ((ch = fgetc(tmp)) != EOF) {
		if (ch == '\n') {
			skip_ws = true;
			continue;
		}
		if (skip_ws && (ch == ' ' || ch == '\t'))
			continue;
		skip_ws = false;
		fputc(ch, out);
	}
}

static void write_json_event(FILE *out, const char *event, size_t added,
			     size_t removed, const struct usbrep_tree *tree,
			     const struct usbrep_node *node)
{
	FILE *tmp = tmpfile();

	if (!tmp)
		return;

	if (node) {
		fputs("{\n", tmp);
		json_kv_str(tmp, 2, "name", USBREP_NAME, true);
		json_kv_str(tmp, 2, "version", USBREP_VERSION, true);
		fputs("  \"node\":\n", tmp);
		json_node(tmp, node, 2);
		fputs("\n}\n", tmp);
	} else if (tree) {
		write_json_report(tmp, tree);
	}

	fputs("{\"event\":", out);
	json_escape(out, event ? event : "snapshot");
	fprintf(out, ",\"added\":%zu,\"removed\":%zu,\"report\":",
		added, removed);
	write_compact_json_from_tmp(tmp, out);
	fputs("}\n", out);
	fclose(tmp);
}

void usbrep_tree_dump_json_event(const struct usbrep_tree *tree,
				 const char *event, size_t added,
				 size_t removed)
{
	if (!tree || !tree->root)
		return;

	write_json_event(stdout, event, added, removed, tree, NULL);
}

void usbrep_node_dump_json_event(const struct usbrep_node *node,
				 const char *event, size_t added,
				 size_t removed)
{
	if (!node)
		return;

	write_json_event(stdout, event, added, removed, NULL, node);
}

int usbrep_export_report(const struct usbrep_tree *tree, bool json,
			 char *out_path, size_t path_len)
{
	time_t now;
	struct tm tm_now;
	FILE *fp;

	if (!tree || !tree->root || !out_path || path_len == 0)
		return -EINVAL;

	now = time(NULL);
	if (!localtime_r(&now, &tm_now))
		return -errno;

	snprintf(out_path, path_len,
		 "usbrep-report-%04d%02d%02d-%02d%02d%02d.%s",
		 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
		 tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec,
		 json ? "json" : "txt");

	fp = fopen(out_path, "w");
	if (!fp)
		return -errno;

	if (json)
		write_json_report(fp, tree);
	else
		write_text_report(fp, tree);

	fclose(fp);
	return 0;
}
