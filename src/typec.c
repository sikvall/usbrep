/* SPDX-License-Identifier: MIT */
/*
 * typec.c - USB Type-C ports, E-Marker cables, PD PDOs, and live power readout
 *
 * Scans /sys/class/typec, /sys/class/usb_power_delivery, and correlated
 * /sys/class/power_supply (plus hwmon mV/mA fallbacks).
 */

#include "sysfs_util.h"
#include "typec.h"
#include "usb_ids.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *usbrep_svid_name(const char *svid)
{
	static char vendor[USBREP_STR_MED];
	char product[USBREP_STR_MED];
	unsigned int vid = 0;

	if (!svid || !svid[0])
		return NULL;
	if (strcasecmp(svid, "ff01") == 0)
		return "DisplayPort";
	if (strcasecmp(svid, "8087") == 0)
		return "Intel Thunderbolt";
	if (strcasecmp(svid, "04b4") == 0)
		return "Cypress";
	if (strcasecmp(svid, "1e4e") == 0)
		return "USB-IF";

	vid = (unsigned int)strtoul(svid, NULL, 16);
	if (vid == 0 || vid > 0xffffu)
		return NULL;

	usb_ids_lookup((uint16_t)vid, 0, vendor, sizeof(vendor),
		       product, sizeof(product));
	return vendor[0] ? vendor : NULL;
}

/* --------------------------------------------------------------------------
 * USB-PD E-Marker Cable VDO decoding (USB PD 3.0 / 3.1)
 * -------------------------------------------------------------------------- */

void usbrep_decode_cable_vdo(struct usbrep_cable_info *c)
{
	unsigned int prod_type;
	unsigned int term_type;
	unsigned int vbus_cur;
	unsigned int max_volt;
	unsigned int ss_code;
	unsigned int latency;
	unsigned int amps = 3;
	unsigned int volts = 20;

	if (!c->has_identity)
		return;

	/* ID Header VDO: VID (15..0), Modal Op (26), Product Type (29..27) */
	c->chip_vid = (uint16_t)(c->id_header & 0xffffu);
	c->modal_operation = ((c->id_header >> 26) & 0x1u) != 0;
	prod_type = (c->id_header >> 27) & 0x7u;
	switch (prod_type) {
	case 3:
		snprintf(c->product_type_str, sizeof(c->product_type_str),
			 "Passive Cable");
		break;
	case 4:
		snprintf(c->product_type_str, sizeof(c->product_type_str),
			 "Active Cable");
		break;
	case 6:
		snprintf(c->product_type_str, sizeof(c->product_type_str),
			 "VCONN-Powered USB Device (VPD)");
		break;
	default:
		snprintf(c->product_type_str, sizeof(c->product_type_str),
			 "Type %u", prod_type);
		break;
	}

	/* Product VDO: PID (31..16), bcdDevice (15..0) */
	c->chip_pid = (uint16_t)((c->product_vdo >> 16) & 0xffffu);
	c->chip_bcd = (uint16_t)(c->product_vdo & 0xffffu);

	if (c->chip_vid != 0)
		usb_ids_lookup(c->chip_vid, c->chip_pid,
			       c->chip_vendor, sizeof(c->chip_vendor),
			       c->chip_product, sizeof(c->chip_product));

	if (c->vdo1 == 0)
		return;

	/* HW (31..28), FW (27..24), EPR (17), VBUS (4), SOP'' (3) */
	c->hw_version = (c->vdo1 >> 28) & 0xfu;
	c->fw_version = (c->vdo1 >> 24) & 0xfu;
	c->epr_capable = ((c->vdo1 >> 17) & 0x1u) != 0;
	c->vbus_through = ((c->vdo1 >> 4) & 0x1u) != 0;
	c->sop_pp_present = ((c->vdo1 >> 3) & 0x1u) != 0;

	/* Bits 12..11: Cable Termination Type */
	term_type = (c->vdo1 >> 11) & 0x3u;
	switch (term_type) {
	case 0:
		snprintf(c->termination, sizeof(c->termination),
			 "Passive (VCONN not required)");
		break;
	case 1:
		snprintf(c->termination, sizeof(c->termination),
			 "Passive (VCONN required)");
		break;
	case 2:
		snprintf(c->termination, sizeof(c->termination),
			 "Active (one end)");
		break;
	case 3:
		snprintf(c->termination, sizeof(c->termination),
			 "Active (both ends)");
		break;
	}

	/* Bits 6..5: VBUS Current Handling Capability */
	vbus_cur = (c->vdo1 >> 5) & 0x3;
	switch (vbus_cur) {
	case 1:
		amps = 3;
		snprintf(c->max_current, sizeof(c->max_current), "3A");
		break;
	case 2:
		amps = 5;
		snprintf(c->max_current, sizeof(c->max_current), "5A");
		break;
	default:
		amps = 3;
		snprintf(c->max_current, sizeof(c->max_current),
			 "Standard (3A)");
		break;
	}

	/* Bits 10..9: Maximum VBUS Voltage (PD 3.0/3.1) */
	max_volt = (c->vdo1 >> 9) & 0x3;
	switch (max_volt) {
	case 0:
		volts = 20;
		snprintf(c->max_voltage, sizeof(c->max_voltage), "20V");
		break;
	case 1:
		volts = 30;
		snprintf(c->max_voltage, sizeof(c->max_voltage), "30V");
		break;
	case 2:
		volts = 40;
		snprintf(c->max_voltage, sizeof(c->max_voltage), "40V");
		break;
	case 3:
		volts = 48;
		snprintf(c->max_voltage, sizeof(c->max_voltage), "50V (EPR)");
		break;
	}

	snprintf(c->max_wattage, sizeof(c->max_wattage), "%uW%s",
		 volts * amps, (max_volt == 3 || c->epr_capable) ? " EPR" : "");

	/* Active Cable VDO 2: Optical (11), Retimer (10), Temp (31..16) */
	if (prod_type == 4 && c->vdo2 != 0) {
		c->has_active_vdo2 = true;
		c->is_optical = ((c->vdo2 >> 11) & 0x1u) != 0;
		c->is_retimer = ((c->vdo2 >> 10) & 0x1u) != 0;
		c->max_op_temp_c = (c->vdo2 >> 24) & 0xffu;
		c->shutdown_temp_c = (c->vdo2 >> 16) & 0xffu;
	}

	/* Bits 2..0: USB Highest Speed */
	ss_code = c->vdo1 & 0x7;
	switch (ss_code) {
	case 0:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "USB 2.0 only (480 Mbps)");
		break;
	case 1:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "USB 3.2 Gen 1 (5 Gbps)");
		break;
	case 2:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "USB 3.2 / USB4 Gen 2 (10-20 Gbps)");
		break;
	case 3:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "USB4 Gen 3 (40 Gbps)");
		break;
	case 4:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "USB4 Gen 4 (80 Gbps)");
		break;
	default:
		snprintf(c->speed_rating, sizeof(c->speed_rating),
			 "Reserved (0x%x)", ss_code);
		break;
	}

	/* Bits 16..13: Cable Latency (rough physical length indicator) */
	latency = (c->vdo1 >> 13) & 0xf;
	if (latency >= 1 && latency <= 8) {
		static const char *const lat_tbl[] = {
			"",
			"<10 ns (~1m)",
			"10-20 ns (~2m)",
			"20-30 ns (~3m)",
			"30-40 ns (~4m)",
			"40-50 ns (~5m)",
			"50-60 ns (~6m)",
			"60-70 ns (~7m)",
			">70 ns (>7m)",
		};

		snprintf(c->latency_hint, sizeof(c->latency_hint),
			 "%s", lat_tbl[latency]);
	}
}

/* --------------------------------------------------------------------------
 * Alternate modes, identity VDOs, cables, partners, and PD PDOs
 * -------------------------------------------------------------------------- */

static void decode_altmode_vdo(struct usbrep_altmode_info *info)
{
	uint32_t vdo = 0;

	if (!info->vdo[0])
		return;

	vdo = (uint32_t)strtoul(info->vdo, NULL, 16);
	if (vdo == 0)
		return;

	/* DisplayPort AltMode (SVID 0xff01) Capabilities VDO */
	if (strcasecmp(info->svid, "ff01") == 0) {
		unsigned int cap = vdo & 0x3u;
		bool multi = ((vdo >> 7) & 0x1u) != 0;
		unsigned int pins = ((vdo >> 8) & 0xffu) |
				    ((vdo >> 16) & 0xffu);
		char pin_str[32] = "";
		size_t pos = 0;
		const char *role = (cap == 1) ? "UFP_D" :
				   (cap == 2) ? "DFP_D" :
				   (cap == 3) ? "DFP_D+UFP_D" : "Reserved";

		if (pins & (1u << 2))
			pos += (size_t)snprintf(pin_str + pos,
						sizeof(pin_str) - pos, "C");
		if (pins & (1u << 3))
			pos += (size_t)snprintf(pin_str + pos,
						sizeof(pin_str) - pos,
						"%sD", pos ? "," : "");
		if (pins & (1u << 4))
			snprintf(pin_str + pos, sizeof(pin_str) - pos,
				 "%sE", pos ? "," : "");

		snprintf(info->decoded_vdo, sizeof(info->decoded_vdo),
			 "%s%s%s%s", role,
			 pin_str[0] ? " pins=" : "", pin_str,
			 multi ? " (DP+USB3)" : " (4-lane DP)");
	} else if (strcasecmp(info->svid, "8087") == 0) {
		snprintf(info->decoded_vdo, sizeof(info->decoded_vdo),
			 "TBT mode=0x%x", vdo & 0xffffu);
	}
}

static void scan_altmodes(struct usbrep_node *parent, const char *dir_path,
			  const char *prefix)
{
	DIR *dir;
	struct dirent *ent;
	size_t plen = strlen(prefix);

	dir = opendir(dir_path);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];
		struct usbrep_node *am;
		struct usbrep_altmode_info *info;
		const char *known;

		if (strncmp(ent->d_name, prefix, plen) != 0)
			continue;
		if (ent->d_name[plen] != '.')
			continue;

		if (snprintf(sub, sizeof(sub), "%s/%s",
			     dir_path, ent->d_name) >= (int)sizeof(sub))
			continue;
		if (!sysfs_is_dir(sub))
			continue;

		am = node_create(USBREP_NODE_TYPEC_ALTMODE, ent->d_name, sub);
		if (!am)
			continue;

		info = &am->data.altmode;
		sysfs_read_str(sub, "svid", info->svid, sizeof(info->svid));
		sysfs_read_str(sub, "mode", info->mode, sizeof(info->mode));
		sysfs_read_str(sub, "vdo", info->vdo, sizeof(info->vdo));
		sysfs_read_str(sub, "active",
			       info->active, sizeof(info->active));
		sysfs_read_str(sub, "description", info->description,
			       sizeof(info->description));

		if (!info->description[0]) {
			known = usbrep_svid_name(info->svid);
			if (known)
				snprintf(info->description,
					 sizeof(info->description),
					 "%s", known);
		}
		decode_altmode_vdo(info);

		snprintf(am->label, sizeof(am->label),
			 "AltMode %.100s%s%.16s [%.16s]",
			 info->description[0] ? info->description : info->svid,
			 info->active[0] ? " active=" : "",
			 info->active[0] ? info->active : "",
			 info->svid[0] ? info->svid : "?");

		if (node_add_child(parent, am) != 0)
			node_free_recursive(am);
	}

	closedir(dir);
}

static void read_identity_vdos(const char *parent_dir, bool *has_id,
			       uint32_t *id_hdr, uint32_t *cert,
			       uint32_t *prod, uint32_t *vdo1,
			       uint32_t *vdo2, uint32_t *vdo3)
{
	char id_dir[USBREP_PATH_MAX];

	if (snprintf(id_dir, sizeof(id_dir), "%s/identity",
		     parent_dir) >= (int)sizeof(id_dir))
		return;
	if (!sysfs_is_dir(id_dir))
		return;

	if (sysfs_read_hex32(id_dir, "id_header", id_hdr))
		*has_id = true;
	sysfs_read_hex32(id_dir, "cert_stat", cert);
	sysfs_read_hex32(id_dir, "product", prod);
	if (vdo1)
		sysfs_read_hex32(id_dir, "product_type_vdo1", vdo1);
	if (vdo2)
		sysfs_read_hex32(id_dir, "product_type_vdo2", vdo2);
	if (vdo3)
		sysfs_read_hex32(id_dir, "product_type_vdo3", vdo3);
}

static void scan_typec_cable(struct usbrep_tree *tree,
			     struct usbrep_node *port_node,
			     const char *port_name,
			     const char *cable_dir)
{
	char cable_id[USBREP_STR_SHORT];
	struct usbrep_node *cable;
	struct usbrep_cable_info *info;
	int plug_idx;

	snprintf(cable_id, sizeof(cable_id), "%.48s-cable", port_name);
	cable = node_create(USBREP_NODE_TYPEC_CABLE, cable_id, cable_dir);
	if (!cable)
		return;

	cable->expanded = true;
	info = &cable->data.cable;

	sysfs_read_str(cable_dir, "type", info->cable_type,
		       sizeof(info->cable_type));
	sysfs_read_str(cable_dir, "plug_type", info->plug_type,
		       sizeof(info->plug_type));
	sysfs_read_str(cable_dir, "usb_power_delivery_revision", info->pd_rev,
		       sizeof(info->pd_rev));

	read_identity_vdos(cable_dir, &info->has_identity,
			   &info->id_header, &info->cert_stat,
			   &info->product_vdo, &info->vdo1,
			   &info->vdo2, &info->vdo3);
	usbrep_decode_cable_vdo(info);

	snprintf(cable->label, sizeof(cable->label),
		 "Cable (%.16s%s%.16s%s%.48s%s%.12s)",
		 info->cable_type[0] ? info->cable_type : "unknown",
		 info->max_wattage[0] ? ", " : "",
		 info->max_wattage,
		 info->speed_rating[0] ? ", " : "",
		 info->speed_rating,
		 info->pd_rev[0] ? ", PD " : "",
		 info->pd_rev);

	for (plug_idx = 0; plug_idx < 2; plug_idx++) {
		char plug_id[USBREP_STR_SHORT];
		char plug_dir[USBREP_PATH_MAX];
		struct usbrep_node *plug;

		snprintf(plug_id, sizeof(plug_id), "%.48s-plug%d",
			 port_name, plug_idx);
		if (snprintf(plug_dir, sizeof(plug_dir), "%s/%s",
			     cable_dir, plug_id) >= (int)sizeof(plug_dir))
			continue;
		if (!sysfs_is_dir(plug_dir))
			continue;

		plug = node_create(USBREP_NODE_TYPEC_PLUG, plug_id, plug_dir);
		if (!plug)
			continue;

		snprintf(plug->label, sizeof(plug->label),
			 "Cable Plug %d (%s)", plug_idx,
			 plug_idx == 0 ? "SOP'" : "SOP''");
		scan_altmodes(plug, plug_dir, plug_id);
		node_sort_children(plug);

		if (node_add_child(cable, plug) != 0)
			node_free_recursive(plug);
	}

	node_sort_children(cable);
	if (node_add_child(port_node, cable) == 0)
		tree->nr_cables++;
	else
		node_free_recursive(cable);
}

static void scan_pd_dir(struct usbrep_node *parent, const char *cap_dir,
			const char *direction)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(cap_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];
		char id[USBREP_STR_SHORT];
		struct usbrep_node *pdo;
		struct usbrep_pdo_info *p;
		const char *colon;
		int flag = 0;

		if (ent->d_name[0] == '.' || strcmp(ent->d_name, "power") == 0)
			continue;
		colon = strchr(ent->d_name, ':');
		if (!colon)
			continue;

		if (snprintf(sub, sizeof(sub), "%s/%s",
			     cap_dir, ent->d_name) >= (int)sizeof(sub))
			continue;
		if (!sysfs_is_dir(sub))
			continue;

		snprintf(id, sizeof(id), "%.12s-%.40s", direction, ent->d_name);
		pdo = node_create(USBREP_NODE_TYPEC_PDO, id, sub);
		if (!pdo)
			continue;

		p = &pdo->data.pdo;
		snprintf(p->direction, sizeof(p->direction), "%s", direction);
		snprintf(p->pdo_type, sizeof(p->pdo_type), "%.48s", colon + 1);

		sysfs_read_int(sub, "voltage", &p->voltage_mv);
		sysfs_read_int(sub, "minimum_voltage", &p->min_voltage_mv);
		sysfs_read_int(sub, "maximum_voltage", &p->max_voltage_mv);
		if (!sysfs_read_int(sub, "maximum_current", &p->current_ma))
			sysfs_read_int(sub, "operational_current",
				       &p->current_ma);
		sysfs_read_int(sub, "operational_power", &p->power_mw);

		if (sysfs_read_int(sub, "dual_role_power", &flag))
			p->dual_role_power = (flag != 0);
		if (sysfs_read_int(sub, "dual_role_data", &flag))
			p->dual_role_data = (flag != 0);
		if (sysfs_read_int(sub, "usb_communication_capable", &flag))
			p->usb_comm = (flag != 0);
		if (sysfs_read_int(sub, "unconstrained_power", &flag))
			p->unconstrained = (flag != 0);

		if (p->power_mw == 0) {
			int v = p->voltage_mv ? p->voltage_mv :
				p->max_voltage_mv;

			if (v > 0 && p->current_ma > 0)
				p->power_mw = (int)(((long)v * p->current_ma) /
						    1000L);
		}

		usbrep_format_pdo_label(p, pdo->label, sizeof(pdo->label));

		if (node_add_child(parent, pdo) != 0)
			node_free_recursive(pdo);
	}

	closedir(dir);
}

static void scan_pd_capabilities(struct usbrep_node *parent,
				 const char *parent_dir)
{
	char sub[USBREP_PATH_MAX];

	if (snprintf(sub, sizeof(sub),
		     "%s/usb_power_delivery/source-capabilities",
		     parent_dir) < (int)sizeof(sub) &&
	    sysfs_is_dir(sub))
		scan_pd_dir(parent, sub, "Source");

	if (snprintf(sub, sizeof(sub),
		     "%s/usb_power_delivery/sink-capabilities",
		     parent_dir) < (int)sizeof(sub) &&
	    sysfs_is_dir(sub))
		scan_pd_dir(parent, sub, "Sink");
}

/* --------------------------------------------------------------------------
 * UCSI / power_supply + hwmon live telemetry
 * -------------------------------------------------------------------------- */

static void read_psy_hwmon_fallback(const char *psy_dir,
				    struct usbrep_typec_port_info *info)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(psy_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char hdir[USBREP_PATH_MAX];
		long mv = 0;
		long ma = 0;

		if (strncmp(ent->d_name, "hwmon", 5) != 0)
			continue;
		if (snprintf(hdir, sizeof(hdir), "%s/%s",
			     psy_dir, ent->d_name) >= (int)sizeof(hdir))
			continue;
		if (!sysfs_is_dir(hdir))
			continue;

		if (info->voltage_now_uv == 0 &&
		    sysfs_read_long(hdir, "in0_input", &mv) && mv > 0)
			info->voltage_now_uv = mv * 1000L;
		if (info->voltage_min_uv == 0 &&
		    sysfs_read_long(hdir, "in0_min", &mv) && mv > 0)
			info->voltage_min_uv = mv * 1000L;
		if (info->voltage_max_uv == 0 &&
		    sysfs_read_long(hdir, "in0_max", &mv) && mv > 0)
			info->voltage_max_uv = mv * 1000L;
		if (info->current_now_ua == 0 &&
		    sysfs_read_long(hdir, "curr1_input", &ma) && ma != 0)
			info->current_now_ua = ma * 1000L;
		if (info->current_max_ua == 0 &&
		    sysfs_read_long(hdir, "curr1_max", &ma) && ma > 0)
			info->current_max_ua = ma * 1000L;
		break;
	}

	closedir(dir);
}

static void detect_power_protocol(struct usbrep_typec_port_info *info)
{
	if (strstr(info->psy_usb_type, "[PD_PPS]") != NULL) {
		snprintf(info->power_protocol, sizeof(info->power_protocol),
			 "USB-PD PPS");
	} else if (strstr(info->psy_usb_type, "[PD]") != NULL ||
		   strcmp(info->power_op_mode, "usb_power_delivery") == 0) {
		snprintf(info->power_protocol, sizeof(info->power_protocol),
			 "USB-PD");
	} else if (strstr(info->psy_usb_type, "[DCP]") != NULL ||
		   strcasecmp(info->psy_charge_type, "Fast") == 0) {
		snprintf(info->power_protocol, sizeof(info->power_protocol),
			 "QC / Fast Charge");
	} else if (info->power_op_mode[0]) {
		snprintf(info->power_protocol, sizeof(info->power_protocol),
			 "USB-C (%.48s)", info->power_op_mode);
	} else {
		info->power_protocol[0] = '\0';
	}
}

static void read_typec_power_supply(const char *port_dir, const char *port_name,
				    struct usbrep_typec_port_info *info)
{
	char dev_base[USBREP_STR_SHORT];
	char psy_name[USBREP_STR_SHORT];
	char psy_dir[USBREP_PATH_MAX];
	int port_idx;
	int online = 0;
	long power_now_uw = 0;
	long mag_ua;

	if (strncmp(port_name, "port", 4) != 0 ||
	    !isdigit((unsigned char)port_name[4]))
		return;

	port_idx = atoi(port_name + 4);
	if (!sysfs_read_link_base(port_dir, "device",
				  dev_base, sizeof(dev_base)))
		return;

	snprintf(psy_name, sizeof(psy_name), "ucsi-source-psy-%.32s%d",
		 dev_base, port_idx + 1);
	if (snprintf(psy_dir, sizeof(psy_dir), "%s/%s",
		     SYSFS_PSY_ROOT, psy_name) >= (int)sizeof(psy_dir))
		return;
	if (!sysfs_is_dir(psy_dir))
		return;

	snprintf(info->psy_name, sizeof(info->psy_name), "%s", psy_name);
	info->psy_online = false;
	info->voltage_now_uv = 0;
	info->voltage_min_uv = 0;
	info->voltage_max_uv = 0;
	info->current_now_ua = 0;
	info->current_max_ua = 0;
	info->signed_current_ua = 0;
	info->power_watts = 0.0;
	info->max_power_watts = 0.0;

	if (sysfs_read_int(psy_dir, "online", &online))
		info->psy_online = (online != 0);
	sysfs_read_str(psy_dir, "status",
		       info->psy_status, sizeof(info->psy_status));
	sysfs_read_str(psy_dir, "usb_type",
		       info->psy_usb_type, sizeof(info->psy_usb_type));
	sysfs_read_str(psy_dir, "charge_type",
		       info->psy_charge_type, sizeof(info->psy_charge_type));
	sysfs_read_long(psy_dir, "voltage_now", &info->voltage_now_uv);
	sysfs_read_long(psy_dir, "voltage_min", &info->voltage_min_uv);
	sysfs_read_long(psy_dir, "voltage_max", &info->voltage_max_uv);
	sysfs_read_long(psy_dir, "current_now", &info->current_now_ua);
	sysfs_read_long(psy_dir, "current_max", &info->current_max_ua);
	sysfs_read_long(psy_dir, "power_now", &power_now_uw);

	read_psy_hwmon_fallback(psy_dir, info);
	detect_power_protocol(info);

	if (strstr(info->power_role, "[source]") != NULL)
		info->is_sourcing = true;
	else if (strstr(info->power_role, "[sink]") != NULL)
		info->is_sourcing = false;
	else
		info->is_sourcing =
			(strcmp(info->psy_status, "Discharging") == 0);

	mag_ua = labs(info->current_now_ua);
	info->signed_current_ua = info->is_sourcing ? -mag_ua : mag_ua;

	if (info->voltage_now_uv > 0 && mag_ua > 0) {
		double v = info->voltage_now_uv / 1000000.0;
		double a = info->signed_current_ua / 1000000.0;

		info->power_watts = v * a;
	} else if (power_now_uw != 0) {
		double w = labs(power_now_uw) / 1000000.0;

		info->power_watts = info->is_sourcing ? -w : w;
	}

	if (info->voltage_max_uv > 0 && info->current_max_ua > 0) {
		double vmax = info->voltage_max_uv / 1000000.0;
		double imax = info->current_max_ua / 1000000.0;

		info->max_power_watts = vmax * imax;
	}
}

static void format_typec_port_label(struct usbrep_node *port)
{
	const struct usbrep_typec_port_info *info = &port->data.typec_port;
	char live[USBREP_STR_SHORT] = "";

	if (info->voltage_now_uv > 0 && info->signed_current_ua != 0) {
		snprintf(live, sizeof(live), " | %.1fV %.2fA (%.1fW)",
			 info->voltage_now_uv / 1000000.0,
			 info->signed_current_ua / 1000000.0,
			 info->power_watts);
	} else if (info->voltage_now_uv > 0) {
		snprintf(live, sizeof(live), " | %.1fV",
			 info->voltage_now_uv / 1000000.0);
	} else if (info->signed_current_ua != 0) {
		snprintf(live, sizeof(live), " | %.2fA (V n/a)",
			 info->signed_current_ua / 1000000.0);
	} else if (info->psy_online && info->psy_status[0]) {
		snprintf(live, sizeof(live), " | %.24s", info->psy_status);
	}

	snprintf(port->label, sizeof(port->label),
		 "%.32s  [%.20s | PD %.8s%.48s]%s%.64s%s",
		 port->id,
		 info->power_op_mode[0] ? info->power_op_mode : "type-c",
		 info->pd_rev[0] ? info->pd_rev : "none",
		 live,
		 info->location[0] ? " (" : "",
		 info->location[0] ? info->location : "",
		 info->location[0] ? ")" : "");
}

static void scan_typec_partner(struct usbrep_node *port_node,
			       const char *port_name,
			       const char *partner_dir)
{
	char partner_id[USBREP_STR_SHORT];
	struct usbrep_node *partner;
	struct usbrep_partner_info *info;

	snprintf(partner_id, sizeof(partner_id), "%.48s-partner", port_name);
	partner = node_create(USBREP_NODE_TYPEC_PARTNER,
			      partner_id, partner_dir);
	if (!partner)
		return;

	partner->expanded = true;
	info = &partner->data.partner;

	sysfs_read_str(partner_dir, "supports_usb_power_delivery",
		       info->supports_pd, sizeof(info->supports_pd));
	sysfs_read_str(partner_dir, "usb_power_delivery_revision",
		       info->pd_rev, sizeof(info->pd_rev));
	if (strcmp(info->pd_rev, "0.0") == 0)
		info->pd_rev[0] = '\0';
	sysfs_read_str(partner_dir, "accessory_mode",
		       info->accessory_mode, sizeof(info->accessory_mode));
	sysfs_read_str(partner_dir, "usb_mode",
		       info->usb_mode, sizeof(info->usb_mode));

	read_identity_vdos(partner_dir, &info->has_identity,
			   &info->id_header, &info->cert_stat,
			   &info->product_vdo, NULL, NULL, NULL);

	if (info->has_identity) {
		info->vid = (uint16_t)(info->id_header & 0xffffu);
		info->host_capable = ((info->id_header >> 31) & 0x1u) != 0;
		info->device_capable = ((info->id_header >> 30) & 0x1u) != 0;
		info->modal_operation = ((info->id_header >> 26) & 0x1u) != 0;
		info->pid = (uint16_t)((info->product_vdo >> 16) & 0xffffu);
		info->bcd_device = (uint16_t)(info->product_vdo & 0xffffu);
		if (info->vid != 0)
			usb_ids_lookup(info->vid, info->pid,
				       info->vendor_name,
				       sizeof(info->vendor_name),
				       info->product_name,
				       sizeof(info->product_name));
	}

	snprintf(partner->label, sizeof(partner->label),
		 "Partner (PD: %s%s%s)",
		 info->supports_pd[0] ? info->supports_pd : "unknown",
		 info->pd_rev[0] ? " rev " : "",
		 info->pd_rev);

	scan_pd_capabilities(partner, partner_dir);
	scan_altmodes(partner, partner_dir, partner_id);
	node_sort_children(partner);

	if (node_add_child(port_node, partner) != 0)
		node_free_recursive(partner);
}

bool usbrep_is_usb_hub_port_name(const char *name)
{
	const char *p;
	const char *sep;

	if (!name || strncmp(name, "usb", 3) != 0)
		return false;

	p = name + 3;
	if (!isdigit((unsigned char)*p))
		return false;
	while (isdigit((unsigned char)*p))
		p++;

	if (*p == '-') {
		sep = "-port";
		if (strncmp(p, sep, 5) != 0)
			return false;
		p += 5;
	} else if (*p == '_') {
		sep = "_port";
		if (strncmp(p, sep, 5) != 0)
			return false;
		p += 5;
	} else {
		return false;
	}

	if (!isdigit((unsigned char)*p))
		return false;
	while (isdigit((unsigned char)*p))
		p++;

	return *p == '\0';
}

void usbrep_format_pdo_label(const struct usbrep_pdo_info *p,
			     char *buf, size_t len)
{
	if (!p || !buf || len == 0)
		return;

	if (p->voltage_mv > 0) {
		snprintf(buf, len, "PD %s: %.1fV @ %.2fA (%.1fW) [%.24s]",
			 p->direction, p->voltage_mv / 1000.0,
			 p->current_ma / 1000.0,
			 p->power_mw / 1000.0, p->pdo_type);
	} else if (p->max_voltage_mv > 0 && p->current_ma > 0) {
		snprintf(buf, len,
			 "PD %s: %.1f-%.1fV @ %.2fA (%.1fW) [%.20s]",
			 p->direction, p->min_voltage_mv / 1000.0,
			 p->max_voltage_mv / 1000.0,
			 p->current_ma / 1000.0,
			 p->power_mw / 1000.0, p->pdo_type);
	} else if (p->max_voltage_mv > 0 && p->power_mw > 0) {
		snprintf(buf, len, "PD %s: %.1f-%.1fV (%.1fW) [%.24s]",
			 p->direction, p->min_voltage_mv / 1000.0,
			 p->max_voltage_mv / 1000.0,
			 p->power_mw / 1000.0, p->pdo_type);
	} else if (p->current_ma > 0) {
		snprintf(buf, len, "PD %s: voltage n/a @ %.2fA [%.32s]",
			 p->direction, p->current_ma / 1000.0, p->pdo_type);
	} else {
		snprintf(buf, len, "PD %s: [%s]",
			 p->direction, p->pdo_type[0] ? p->pdo_type : "unknown");
	}
}

static bool resolve_hub_port_usb_device(const char *typec_port_dir,
					const char *hub_port_name,
					char *dev_id, size_t dev_id_len,
					char *dev_dir, size_t dev_dir_len)
{
	char link_path[USBREP_PATH_MAX];
	char resolved[PATH_MAX];
	char device_id[USBREP_STR_SHORT];

	if (snprintf(link_path, sizeof(link_path), "%s/%s",
		     typec_port_dir, hub_port_name) >= (int)sizeof(link_path))
		return false;
	if (!realpath(link_path, resolved))
		return false;
	if (!sysfs_read_link_base(resolved, "device",
				  device_id, sizeof(device_id)))
		return false;
	if (!device_id[0] || strchr(device_id, ':') != NULL)
		return false;

	snprintf(dev_id, dev_id_len, "%s", device_id);
	if (snprintf(dev_dir, dev_dir_len, "%s/%s",
		     SYSFS_USB_ROOT, device_id) >= (int)dev_dir_len)
		return false;

	return sysfs_is_dir(dev_dir);
}

static void collect_linked_usb_ports(const char *port_dir,
				     char *ports_out, size_t ports_len,
				     char *devs_out, size_t devs_len)
{
	DIR *dir;
	struct dirent *ent;
	size_t p_used = 0;
	size_t d_used = 0;

	ports_out[0] = '\0';
	devs_out[0] = '\0';
	dir = opendir(port_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char dev_id[USBREP_STR_SHORT];
		char dev_dir[USBREP_PATH_MAX];
		char prod[USBREP_STR_MED];
		char spd[USBREP_STR_SHORT];
		uint32_t vid = 0, pid = 0;
		int written;

		if (!usbrep_is_usb_hub_port_name(ent->d_name))
			continue;

		written = snprintf(ports_out + p_used, ports_len - p_used,
				   "%s%s", p_used > 0 ? ", " : "",
				   ent->d_name);
		if (written > 0 && (size_t)written < ports_len - p_used)
			p_used += (size_t)written;

		/*
		 * Hub port numbers are not USB device addresses. Follow the
		 * hub-port "device" symlink (e.g. usb3-port4 -> 3-4).
		 */
		if (!resolve_hub_port_usb_device(port_dir, ent->d_name,
						 dev_id, sizeof(dev_id),
						 dev_dir, sizeof(dev_dir)))
			continue;

		sysfs_read_str(dev_dir, "product", prod, sizeof(prod));
		sysfs_read_str(dev_dir, "speed", spd, sizeof(spd));
		sysfs_read_hex32(dev_dir, "idVendor", &vid);
		sysfs_read_hex32(dev_dir, "idProduct", &pid);

		written = snprintf(devs_out + d_used, devs_len - d_used,
				   "%s%s %s [%04x:%04x] (%sM)",
				   d_used > 0 ? ", " : "",
				   dev_id,
				   prod[0] ? prod : "USB Device",
				   vid & 0xffffu, pid & 0xffffu,
				   spd[0] ? spd : "?");
		if (written > 0 && (size_t)written < devs_len - d_used)
			d_used += (size_t)written;
	}

	closedir(dir);
}

static void read_physical_location(const char *port_dir,
				   char *out, size_t out_len)
{
	char loc_dir[USBREP_PATH_MAX];
	char panel[32], horiz[32], vert[32];

	out[0] = '\0';
	if (snprintf(loc_dir, sizeof(loc_dir), "%s/physical_location",
		     port_dir) >= (int)sizeof(loc_dir))
		return;

	sysfs_read_str(loc_dir, "panel", panel, sizeof(panel));
	sysfs_read_str(loc_dir, "horizontal_position", horiz, sizeof(horiz));
	sysfs_read_str(loc_dir, "vertical_position", vert, sizeof(vert));

	if (panel[0] || horiz[0] || vert[0]) {
		snprintf(out, out_len, "%s%s%s%s%s",
			 panel,
			 (panel[0] && horiz[0]) ? ", " : "",
			 horiz,
			 ((panel[0] || horiz[0]) && vert[0]) ? ", " : "",
			 vert);
	}
}

void scan_typec_group(struct usbrep_tree *tree, struct usbrep_node *group)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(SYSFS_TYPEC_ROOT);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char port_dir[USBREP_PATH_MAX];
		char sub_dir[USBREP_PATH_MAX];
		struct usbrep_node *port;
		struct usbrep_typec_port_info *info;

		if (strncmp(ent->d_name, "port", 4) != 0)
			continue;
		if (strchr(ent->d_name, '-') || strchr(ent->d_name, '.'))
			continue;

		if (snprintf(port_dir, sizeof(port_dir), "%s/%s",
			     SYSFS_TYPEC_ROOT,
			     ent->d_name) >= (int)sizeof(port_dir))
			continue;
		if (!sysfs_is_dir(port_dir))
			continue;

		port = node_create(USBREP_NODE_TYPEC_PORT,
				   ent->d_name, port_dir);
		if (!port)
			continue;

		port->expanded = true;
		info = &port->data.typec_port;

		sysfs_read_str(port_dir, "data_role",
			       info->data_role, sizeof(info->data_role));
		sysfs_read_str(port_dir, "power_role",
			       info->power_role, sizeof(info->power_role));
		sysfs_read_str(port_dir, "preferred_role",
			       info->preferred_role,
			       sizeof(info->preferred_role));
		sysfs_read_str(port_dir, "power_operation_mode",
			       info->power_op_mode,
			       sizeof(info->power_op_mode));
		sysfs_read_str(port_dir, "usb_typec_revision",
			       info->typec_rev, sizeof(info->typec_rev));
		sysfs_read_str(port_dir, "usb_power_delivery_revision",
			       info->pd_rev, sizeof(info->pd_rev));
		sysfs_read_str(port_dir, "orientation",
			       info->orientation, sizeof(info->orientation));
		sysfs_read_str(port_dir, "vconn_source",
			       info->vconn_source, sizeof(info->vconn_source));
		sysfs_read_str(port_dir, "usb_capability",
			       info->usb_capability,
			       sizeof(info->usb_capability));

		read_physical_location(port_dir, info->location,
				       sizeof(info->location));
		collect_linked_usb_ports(port_dir, info->linked_usb_ports,
					 sizeof(info->linked_usb_ports),
					 info->connected_usb,
					 sizeof(info->connected_usb));
		read_typec_power_supply(port_dir, ent->d_name, info);
		usbrep_power_hist_push(&info->hist, info->voltage_now_uv,
				       info->signed_current_ua,
				       info->power_watts);

		if (snprintf(sub_dir, sizeof(sub_dir), "%s/%s-cable",
			     port_dir, ent->d_name) < (int)sizeof(sub_dir) &&
		    sysfs_is_dir(sub_dir))
			scan_typec_cable(tree, port, ent->d_name, sub_dir);

		if (snprintf(sub_dir, sizeof(sub_dir), "%s/%s-partner",
			     port_dir, ent->d_name) < (int)sizeof(sub_dir) &&
		    sysfs_is_dir(sub_dir))
			scan_typec_partner(port, ent->d_name, sub_dir);

		scan_pd_capabilities(port, port_dir);
		scan_altmodes(port, port_dir, ent->d_name);
		node_sort_children(port);
		format_typec_port_label(port);

		if (node_add_child(group, port) == 0)
			tree->nr_typec_ports++;
		else
			node_free_recursive(port);
	}

	closedir(dir);
	node_sort_children(group);
}

static bool refresh_power_recursive(struct usbrep_node *node)
{
	bool changed = false;
	size_t i;

	if (!node || node->state == USBREP_STATE_DISCONNECTED)
		return false;

	if (node->type == USBREP_NODE_POWER_SUPPLY ||
	    node->type == USBREP_NODE_EXTCON) {
		if (refresh_power_node(node))
			changed = true;
	} else if (node->type == USBREP_NODE_TYPEC_PORT &&
		   node->sysfs_path[0]) {
		struct usbrep_typec_port_info prev = node->data.typec_port;
		struct usbrep_typec_port_info *cur = &node->data.typec_port;

		sysfs_read_str(node->sysfs_path, "power_role",
			       cur->power_role, sizeof(cur->power_role));
		sysfs_read_str(node->sysfs_path, "power_operation_mode",
			       cur->power_op_mode, sizeof(cur->power_op_mode));
		read_typec_power_supply(node->sysfs_path, node->id, cur);
		usbrep_power_hist_push(&cur->hist, cur->voltage_now_uv,
				       cur->signed_current_ua,
				       cur->power_watts);

		if (cur->psy_online != prev.psy_online ||
		    cur->voltage_now_uv != prev.voltage_now_uv ||
		    cur->signed_current_ua != prev.signed_current_ua ||
		    cur->is_sourcing != prev.is_sourcing ||
		    strcmp(cur->psy_status, prev.psy_status) != 0 ||
		    strcmp(cur->power_role, prev.power_role) != 0 ||
		    strcmp(cur->power_op_mode, prev.power_op_mode) != 0) {
			format_typec_port_label(node);
			changed = true;
		}
	}

	for (i = 0; i < node->nr_children; i++) {
		if (refresh_power_recursive(node->children[i]))
			changed = true;
	}

	return changed;
}

bool usbrep_tree_refresh_power(struct usbrep_tree *tree)
{
	if (!tree || !tree->root)
		return false;

	return refresh_power_recursive(tree->root);
}
