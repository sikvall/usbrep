/* SPDX-License-Identifier: MIT */
/*
 * ui_details.c - Scrollable node-specific Details pane renderer for usbrep
 */

#include "theme.h"
#include "ui_details.h"
#include "usb_desc.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct detail_ctx {
	WINDOW *win;
	int max_y;
	int max_x;
	int scroll;
	int line;
};

static void detail_kv(struct detail_ctx *ctx, const char *key,
		      const char *fmt, ...)
{
	char val[USBREP_STR_LONG];
	va_list ap;
	int y;
	int avail;

	va_start(ap, fmt);
	vsnprintf(val, sizeof(val), fmt, ap);
	va_end(ap);

	if (!val[0])
		return;

	y = ctx->line - ctx->scroll + 2;
	if (ctx->line >= ctx->scroll && y < ctx->max_y - 1) {
		wattron(ctx->win, COLOR_PAIR(CP_LABEL) | A_BOLD);
		mvwprintw(ctx->win, y, 2, "%-16s", key);
		wattroff(ctx->win, COLOR_PAIR(CP_LABEL) | A_BOLD);

		avail = ctx->max_x - 20;
		if (avail > 0) {
			wattron(ctx->win, COLOR_PAIR(CP_TITLE));
			mvwaddnstr(ctx->win, y, 19, val, avail);
			wattroff(ctx->win, COLOR_PAIR(CP_TITLE));
		}
	}

	ctx->line++;
}

static void detail_section(struct detail_ctx *ctx, const char *title)
{
	int y;

	if (ctx->line > 0)
		ctx->line++;

	y = ctx->line - ctx->scroll + 2;
	if (ctx->line >= ctx->scroll && y < ctx->max_y - 1) {
		wattron(ctx->win, COLOR_PAIR(CP_TITLE) | A_BOLD | A_UNDERLINE);
		mvwprintw(ctx->win, y, 2, "%s", title);
		wattroff(ctx->win, COLOR_PAIR(CP_TITLE) | A_BOLD | A_UNDERLINE);
	}

	ctx->line++;
}

static void format_duration(long ms, char *buf, size_t len)
{
	long secs = ms / 1000;
	long mins = secs / 60;
	long hrs = mins / 60;

	if (hrs > 0)
		snprintf(buf, len, "%ldh %02ldm %02lds",
			 hrs, mins % 60, secs % 60);
	else if (mins > 0)
		snprintf(buf, len, "%ldm %02lds", mins, secs % 60);
	else
		snprintf(buf, len, "%lds", secs);
}

static void draw_usb_details(struct detail_ctx *ctx,
			     const struct usbrep_usb_info *u)
{
	char speed_buf[USBREP_STR_MED];

	usbrep_speed_str(u->speed, speed_buf, sizeof(speed_buf));

	detail_section(ctx, "USB Identity");
	detail_kv(ctx, "Bus / Device:",
		  "Bus %03d, Device %03d", u->busnum, u->devnum);
	detail_kv(ctx, "Vendor:Product:", "%04x:%04x", u->vid, u->pid);
	if (u->bcd_device != 0)
		detail_kv(ctx, "Firmware (BCD):", "%x.%02x",
			  (u->bcd_device >> 8) & 0xffu, u->bcd_device & 0xffu);
	detail_kv(ctx, "Manufacturer:", "%s",
		  u->manufacturer[0] ? u->manufacturer : u->db_vendor);
	detail_kv(ctx, "Product:", "%s",
		  u->product[0] ? u->product : u->db_product);
	if (u->serial[0])
		detail_kv(ctx, "Serial:", "%s", u->serial);

	detail_section(ctx, "Link & Class");
	detail_kv(ctx, "USB Version:", "%s",
		  u->version[0] ? u->version : "Unknown");
	detail_kv(ctx, "Link Speed:", "%s", speed_buf);
	if (u->rx_lanes > 0 || u->tx_lanes > 0)
		detail_kv(ctx, "Lanes (RX/TX):", "%d / %d",
			  u->rx_lanes, u->tx_lanes);
	detail_kv(ctx, "Class:", "0x%02x (%s)", u->dev_class,
		  usbrep_usb_class_str(u->dev_class));
	if (u->removable[0])
		detail_kv(ctx, "Removable:", "%s", u->removable);
	if (u->max_children > 0)
		detail_kv(ctx, "Hub Ports:", "%d", u->max_children);
	if (u->num_interfaces > 0)
		detail_kv(ctx, "Interfaces:", "%d", u->num_interfaces);
	if (u->driver[0])
		detail_kv(ctx, "Driver:", "%s", u->driver);
	if (u->associations[0])
		detail_kv(ctx, "Associations:", "%s", u->associations);
	if (u->bos_summary[0]) {
		detail_section(ctx, "BOS Capabilities");
		detail_kv(ctx, "Decoded BOS:", "%s", u->bos_summary);
	}

	detail_section(ctx, "Power & Uptime");
	if (u->max_power[0])
		detail_kv(ctx, "Max Power:", "%s (%s%s)", u->max_power,
			  u->self_powered ? "Self-Powered" : "Bus-Powered",
			  u->remote_wakeup ? ", RemoteWakeup" : "");
	if (u->downstream_ma > 0)
		detail_kv(ctx, "Downstream Sum:", "%d mA (all child devices)",
			  u->downstream_ma);
	if (u->ltm_capable)
		detail_kv(ctx, "LTM Capable:", "yes");
	if (u->power_state[0])
		detail_kv(ctx, "Runtime PM:", "%s (control: %s)",
			  u->power_state,
			  u->power_control[0] ? u->power_control : "?");
	if (u->connected_ms > 0) {
		char conn_s[32], act_s[32];

		format_duration(u->connected_ms, conn_s, sizeof(conn_s));
		format_duration(u->active_ms, act_s, sizeof(act_s));
		detail_kv(ctx, "Connected:", "%s (active: %s)", conn_s, act_s);
	}
}

static void draw_iface_details(struct detail_ctx *ctx,
			       const struct usbrep_iface_info *ifp)
{
	size_t i;

	detail_section(ctx, "Interface");
	detail_kv(ctx, "Number / Alt:",
		  "%d (alt %d)", ifp->iface_num, ifp->alt_setting);
	detail_kv(ctx, "Class:", "0x%02x (%s)", ifp->iface_class,
		  usbrep_usb_class_str(ifp->iface_class));
	detail_kv(ctx, "SubClass/Proto:", "0x%02x / 0x%02x",
		  ifp->iface_subclass, ifp->iface_protocol);
	detail_kv(ctx, "Endpoints:", "%d", ifp->num_endpoints);
	detail_kv(ctx, "Kernel Driver:", "%s",
		  ifp->driver[0] ? ifp->driver : "(none bound)");
	if (ifp->description[0])
		detail_kv(ctx, "Description:", "%s", ifp->description);
	if (ifp->dev_nodes[0])
		detail_kv(ctx, "OS Devices:", "%s", ifp->dev_nodes);
	if (ifp->class_detail[0])
		detail_kv(ctx, "Class Detail:", "%s", ifp->class_detail);

	if (ifp->nr_endpoints > 0) {
		detail_section(ctx, "Parsed Endpoints");
		for (i = 0; i < ifp->nr_endpoints; i++) {
			const struct usbrep_endpoint_info *ep =
				&ifp->endpoints[i];
			char key[32];

			snprintf(key, sizeof(key), "EP 0x%02x (%s):",
				 ep->address,
				 (ep->address & 0x80) ? "IN" : "OUT");
			detail_kv(ctx, key, "%-11s %4u B (int %u)",
				  usbrep_ep_type_str(ep->xfer_type),
				  ep->max_packet, ep->interval);
		}
	}
}

static void draw_typec_port_details(struct detail_ctx *ctx,
				    const struct usbrep_typec_port_info *p)
{
	detail_section(ctx, "USB Type-C Port");
	detail_kv(ctx, "Data Role:", "%s", p->data_role);
	detail_kv(ctx, "Power Role:", "%s", p->power_role);
	if (p->preferred_role[0])
		detail_kv(ctx, "Preferred Role:", "%s", p->preferred_role);
	detail_kv(ctx, "Power Mode:", "%s", p->power_op_mode);
	detail_kv(ctx, "Type-C Rev:", "%s", p->typec_rev);
	detail_kv(ctx, "USB-PD Rev:", "%s", p->pd_rev);
	if (p->orientation[0])
		detail_kv(ctx, "Orientation:", "%s", p->orientation);
	if (p->vconn_source[0])
		detail_kv(ctx, "VCONN Source:", "%s", p->vconn_source);
	if (p->usb_capability[0])
		detail_kv(ctx, "USB Capability:", "%s", p->usb_capability);
	if (p->location[0])
		detail_kv(ctx, "Location:", "%s", p->location);
	if (p->linked_usb_ports[0])
		detail_kv(ctx, "USB Bus Ports:", "%s", p->linked_usb_ports);
	if (p->connected_usb[0])
		detail_kv(ctx, "Connected USB:", "%s", p->connected_usb);

	if (p->psy_name[0]) {
		detail_section(ctx, "Live Power Telemetry");
		detail_kv(ctx, "Power Online:", "%s (%s)",
			  p->psy_online ? "yes" : "no",
			  p->psy_status[0] ? p->psy_status : "unknown");
		if (p->power_protocol[0])
			detail_kv(ctx, "Protocol:", "%s", p->power_protocol);
		detail_kv(ctx, "Power Flow:", "%s",
			  p->is_sourcing ?
			  "Transmitting (negative)" : "Receiving (positive)");
		if (p->psy_usb_type[0])
			detail_kv(ctx, "USB Power Type:", "%s",
				  p->psy_usb_type);
		if (p->voltage_now_uv > 0 || p->signed_current_ua != 0) {
			double v = p->voltage_now_uv / 1000000.0;
			double a = p->signed_current_ua / 1000000.0;

			if (p->voltage_now_uv > 0)
				detail_kv(ctx, "Live Voltage:",
					  "%.2f V (range %.2f-%.2f V)", v,
					  p->voltage_min_uv / 1000000.0,
					  p->voltage_max_uv / 1000000.0);
			else
				detail_kv(ctx, "Live Voltage:",
					  "Not reported by EC");

			detail_kv(ctx, "Live Current:", "%.2f A (max %.2f A)",
				  a, p->current_max_ua / 1000000.0);

			if (p->voltage_now_uv > 0)
				detail_kv(ctx, "Power Calc:",
					  "%.2f V x %.2f A = %.2f W",
					  v, a, p->power_watts);
			else
				detail_kv(ctx, "Power Calc:",
					  "N/A (voltage not reported)");

			if (p->max_power_watts > 0.0)
				detail_kv(ctx, "Max Negotiated:",
					  "%.2f W (%.2f V x %.2f A)",
					  p->max_power_watts,
					  p->voltage_max_uv / 1000000.0,
					  p->current_max_ua / 1000000.0);
		} else {
			detail_kv(ctx, "Live V / A / W:",
				  "Not reported by EC (0V / 0A)");
		}
		if (p->hist.nr > 0) {
			char spark[USBREP_STR_DESC];
			double min_w = 0.0;
			double max_w = 0.0;

			usbrep_power_hist_sparkline(&p->hist, spark,
						    sizeof(spark));
			detail_kv(ctx, "Power 60s:", "%s", spark);
			if (usbrep_power_hist_watts_range(&p->hist, &min_w,
							  &max_w))
				detail_kv(ctx, "Power Range:",
					  "%.2f W .. %.2f W (%u samples)",
					  min_w, max_w, p->hist.nr);
		}
		detail_kv(ctx, "Supply Source:", "%s", p->psy_name);
		if (p->debug_note[0])
			detail_kv(ctx, "Debugfs Probe:", "%s", p->debug_note);
	}
}

static void draw_psy_details(struct detail_ctx *ctx,
			     const struct usbrep_psy_info *p)
{
	detail_section(ctx, p->is_battery ? "System Battery" :
		       (strcmp(p->psy_type, "Mains") == 0 ||
			strcmp(p->psy_type, "UPS") == 0) ?
		       "AC / Mains Supply" : "USB Power Supply");
	detail_kv(ctx, "Protocol:", "%s", p->protocol);
	detail_kv(ctx, "Status:", "%s (%s)",
		  p->status[0] ? p->status : "Unknown",
		  p->online ? "online" : "offline");
	if (p->usb_type[0])
		detail_kv(ctx, "USB Power Type:", "%s", p->usb_type);
	if (p->charge_type[0])
		detail_kv(ctx, "Charge Type:", "%s", p->charge_type);
	if (p->capacity >= 0)
		detail_kv(ctx, "Capacity:", "%d%%", p->capacity);
	if (p->cycle_count >= 0)
		detail_kv(ctx, "Cycle Count:", "%d", p->cycle_count);
	if (p->model[0])
		detail_kv(ctx, "Model:", "%s", p->model);

	detail_section(ctx, "Live Measurements");
	if (p->voltage_now_uv > 0 || p->current_now_ua != 0 ||
	    p->power_watts != 0.0) {
		double v = p->voltage_now_uv / 1000000.0;
		double a = p->current_now_ua / 1000000.0;

		if (p->voltage_now_uv > 0)
			detail_kv(ctx, "Voltage:",
				  "%.2f V (range %.2f-%.2f V)", v,
				  p->voltage_min_uv / 1000000.0,
				  p->voltage_max_uv / 1000000.0);
		else
			detail_kv(ctx, "Voltage:", "Not reported by EC");

		detail_kv(ctx, "Current:", "%.2f A (max %.2f A)",
			  a, p->current_max_ua / 1000000.0);

		if (p->voltage_now_uv > 0 || p->power_watts != 0.0)
			detail_kv(ctx, "Power Calc:",
				  "%.2f V x %.2f A = %.2f W",
				  v, a, p->power_watts);
		else
			detail_kv(ctx, "Power Calc:",
				  "N/A (voltage not reported)");

		if (p->max_power_watts > 0.0)
			detail_kv(ctx, "Max Rated:", "%.2f W",
				  p->max_power_watts);
	} else {
		detail_kv(ctx, "Live V / A / W:", "0V / 0A (not reported)");
	}

	if (p->input_volt_lim_uv > 0 || p->input_curr_lim_ua > 0)
		detail_kv(ctx, "Input Limits:", "%.2f V / %.2f A",
			  p->input_volt_lim_uv / 1000000.0,
			  p->input_curr_lim_ua / 1000000.0);
	if (p->temp_decideg_c > -9000)
		detail_kv(ctx, "Temperature:", "%.1f C",
			  p->temp_decideg_c / 10.0);

	if (p->hist.nr > 0) {
		char spark[USBREP_STR_DESC];
		double min_w = 0.0;
		double max_w = 0.0;

		usbrep_power_hist_sparkline(&p->hist, spark, sizeof(spark));
		detail_kv(ctx, "Power 60s:", "%s", spark);
		if (usbrep_power_hist_watts_range(&p->hist, &min_w, &max_w))
			detail_kv(ctx, "Power Range:",
				  "%.2f W .. %.2f W (%u samples)",
				  min_w, max_w, p->hist.nr);
	}
}

static void draw_extcon_details(struct detail_ctx *ctx,
				const struct usbrep_extcon_info *e)
{
	detail_section(ctx, "Extcon Cable Detector");
	if (e->name[0])
		detail_kv(ctx, "Device Name:", "%s", e->name);
	detail_kv(ctx, "Active Cables:", "%s",
		  e->active_cables[0] ? e->active_cables : "(none)");
}

static void draw_pdo_details(struct detail_ctx *ctx,
			     const struct usbrep_pdo_info *p)
{
	detail_section(ctx, "Power Delivery Object (PDO)");
	detail_kv(ctx, "Direction:", "%s", p->direction);
	detail_kv(ctx, "Supply Type:", "%s", p->pdo_type);
	if (p->voltage_mv > 0)
		detail_kv(ctx, "Voltage:", "%.2f V (%d mV)",
			  p->voltage_mv / 1000.0, p->voltage_mv);
	else if (p->max_voltage_mv == 0)
		detail_kv(ctx, "Voltage:", "Not reported by firmware");
	if (p->max_voltage_mv > 0)
		detail_kv(ctx, "Voltage Range:", "%.2f V - %.2f V",
			  p->min_voltage_mv / 1000.0,
			  p->max_voltage_mv / 1000.0);
	if (p->current_ma > 0)
		detail_kv(ctx, "Current:", "%.2f A (%d mA)",
			  p->current_ma / 1000.0, p->current_ma);
	if (p->power_mw > 0)
		detail_kv(ctx, "Power:", "%.1f W (%d mW)",
			  p->power_mw / 1000.0, p->power_mw);

	detail_section(ctx, "PD Capability Flags");
	detail_kv(ctx, "Dual-Role Power:", "%s",
		  p->dual_role_power ? "yes" : "no");
	detail_kv(ctx, "Dual-Role Data:", "%s",
		  p->dual_role_data ? "yes" : "no");
	detail_kv(ctx, "USB Comm:", "%s", p->usb_comm ? "yes" : "no");
	detail_kv(ctx, "Unconstrained:", "%s",
		  p->unconstrained ? "yes" : "no");
}

static void draw_cable_details(struct detail_ctx *ctx,
			       const struct usbrep_cable_info *c)
{
	detail_section(ctx, "USB-C Cable");
	detail_kv(ctx, "Cable Type:", "%s",
		  c->cable_type[0] ? c->cable_type : "Unknown");
	detail_kv(ctx, "Plug Type:", "%s",
		  c->plug_type[0] ? c->plug_type : "Unknown");
	detail_kv(ctx, "USB-PD Rev:", "%s",
		  c->pd_rev[0] ? c->pd_rev : "Unknown");

	if (!c->has_identity)
		return;

	detail_section(ctx, "E-Marker Chip Identity");
	if (c->chip_vid != 0)
		detail_kv(ctx, "Chip VID:PID:", "%04x:%04x (bcd %x.%02x)",
			  c->chip_vid, c->chip_pid,
			  (c->chip_bcd >> 8) & 0xffu, c->chip_bcd & 0xffu);
	if (c->chip_vendor[0])
		detail_kv(ctx, "Chip Vendor:", "%s", c->chip_vendor);
	if (c->chip_product[0])
		detail_kv(ctx, "Chip Product:", "%s", c->chip_product);
	if (c->product_type_str[0])
		detail_kv(ctx, "Cable Class:", "%s (AltMode: %s)",
			  c->product_type_str,
			  c->modal_operation ? "yes" : "no");
	if (c->cert_stat != 0)
		detail_kv(ctx, "USB-IF XID:", "0x%08x", c->cert_stat);
	detail_kv(ctx, "HW / FW Rev:", "HW %u / FW %u",
		  c->hw_version, c->fw_version);

	detail_section(ctx, "Power & Data Capabilities");
	if (c->max_wattage[0])
		detail_kv(ctx, "Power Rating:", "%s (%s @ %s)", c->max_wattage,
			  c->max_voltage[0] ? c->max_voltage : "?",
			  c->max_current[0] ? c->max_current : "?");
	else if (c->max_current[0])
		detail_kv(ctx, "Max Current:", "%s", c->max_current);
	if (c->speed_rating[0])
		detail_kv(ctx, "Data Transfer:", "%s", c->speed_rating);
	if (c->termination[0])
		detail_kv(ctx, "Termination:", "%s", c->termination);
	detail_kv(ctx, "EPR / VBUS / SOP'':",
		  "EPR=%s  VBUS=%s  SOP''=%s",
		  c->epr_capable ? "yes" : "no",
		  c->vbus_through ? "yes" : "no",
		  c->sop_pp_present ? "yes" : "no");
	if (c->latency_hint[0])
		detail_kv(ctx, "Latency/Length:", "%s", c->latency_hint);
	if (c->has_active_vdo2) {
		detail_kv(ctx, "Active Cable:", "%s, %s",
			  c->is_optical ? "Optical" : "Copper",
			  c->is_retimer ? "Retimer" : "Redriver");
		if (c->max_op_temp_c || c->shutdown_temp_c)
			detail_kv(ctx, "Thermal Limits:",
				  "Op %uC / Shutdown %uC",
				  c->max_op_temp_c, c->shutdown_temp_c);
	}
	detail_kv(ctx, "Raw VDOs:", "ID=0x%08x V1=0x%08x",
		  c->id_header, c->vdo1);
}

static void draw_usb4_details(struct detail_ctx *ctx,
			      const struct usbrep_node *node)
{
	const struct usbrep_usb4_info *u = &node->data.usb4;

	if (node->type == USBREP_NODE_USB4_DOMAIN) {
		detail_section(ctx, "USB4 / Thunderbolt Domain");
		detail_kv(ctx, "Security:", "%s",
			  u->security[0] ? u->security : "unknown");
		detail_kv(ctx, "IOMMU DMA:", "%s",
			  u->iommu_dma_protection > 0 ? "protected" :
			  (u->iommu_dma_protection == 0 ? "unprotected" :
			   "not reported"));
		if (u->deauthorization >= 0)
			detail_kv(ctx, "Deauthorization:", "%s",
				  u->deauthorization ? "supported" :
				  "not supported");
		return;
	}

	detail_section(ctx, "USB4 / Thunderbolt Identity");
	detail_kv(ctx, "Vendor:Device:", "%04x:%04x",
		  u->vendor_id, u->device_id);
	if (u->vendor_name[0])
		detail_kv(ctx, "Vendor:", "%s", u->vendor_name);
	if (u->device_name[0])
		detail_kv(ctx, "Device:", "%s", u->device_name);
	if (u->generation > 0)
		detail_kv(ctx, "Generation:", "USB4 / Thunderbolt Gen %d",
			  u->generation);
	if (u->nvm_version[0])
		detail_kv(ctx, "NVM Firmware:", "%s", u->nvm_version);
	if (u->authorized >= 0)
		detail_kv(ctx, "Authorized:", "%s",
			  u->authorized ? "yes" : "no");
	if (u->rx_speed[0] || u->tx_speed[0]) {
		detail_section(ctx, "High-Speed Link");
		if (u->rx_speed[0])
			detail_kv(ctx, "RX Link:", "%s (%d lanes)",
				  u->rx_speed, u->rx_lanes);
		if (u->tx_speed[0])
			detail_kv(ctx, "TX Link:", "%s (%d lanes)",
				  u->tx_speed, u->tx_lanes);
	}
	if (u->unique_id[0])
		detail_kv(ctx, "Unique ID:", "%s", u->unique_id);
}

static void draw_partner_details(struct detail_ctx *ctx,
				 const struct usbrep_partner_info *p)
{
	detail_section(ctx, "USB-C Partner");
	detail_kv(ctx, "Supports PD:", "%s", p->supports_pd);
	if (p->pd_rev[0])
		detail_kv(ctx, "USB-PD Rev:", "%s", p->pd_rev);
	if (p->accessory_mode[0])
		detail_kv(ctx, "Accessory Mode:", "%s", p->accessory_mode);
	if (p->usb_mode[0])
		detail_kv(ctx, "USB Mode:", "%s", p->usb_mode);

	if (p->has_identity) {
		detail_section(ctx, "Partner Identity VDO");
		if (p->vid != 0)
			detail_kv(ctx, "VID:PID (BCD):",
				  "%04x:%04x (%x.%02x)", p->vid, p->pid,
				  (p->bcd_device >> 8) & 0xffu,
				  p->bcd_device & 0xffu);
		if (p->vendor_name[0])
			detail_kv(ctx, "Vendor:", "%s", p->vendor_name);
		if (p->product_name[0])
			detail_kv(ctx, "Product:", "%s", p->product_name);
		detail_kv(ctx, "Capabilities:",
			  "Host=%s Dev=%s AltMode=%s",
			  p->host_capable ? "yes" : "no",
			  p->device_capable ? "yes" : "no",
			  p->modal_operation ? "yes" : "no");
		if (p->cert_stat != 0)
			detail_kv(ctx, "USB-IF XID:", "0x%08x", p->cert_stat);
		detail_kv(ctx, "Raw VDOs:", "ID=0x%08x Prod=0x%08x",
			  p->id_header, p->product_vdo);
	}
}

static void draw_altmode_details(struct detail_ctx *ctx,
				 const struct usbrep_altmode_info *am)
{
	detail_section(ctx, "Alternate Mode");
	detail_kv(ctx, "Description:", "%s",
		  am->description[0] ? am->description : "Unknown");
	detail_kv(ctx, "SVID:", "%s", am->svid);
	detail_kv(ctx, "Mode Index:", "%s", am->mode);
	detail_kv(ctx, "Active:", "%s", am->active);
	if (am->decoded_vdo[0])
		detail_kv(ctx, "Decoded VDO:", "%s", am->decoded_vdo);
	detail_kv(ctx, "Raw VDO:", "%s", am->vdo);
}

int usbrep_ui_draw_details(WINDOW *win, const struct usbrep_node *node,
			   int scroll_offset, bool focused)
{
	struct detail_ctx ctx;
	int border_cp = focused ? CP_BORDER_ACTIVE : CP_BORDER;
	int visible_h;

	ctx.win = win;
	getmaxyx(win, ctx.max_y, ctx.max_x);
	ctx.scroll = scroll_offset > 0 ? scroll_offset : 0;
	ctx.line = 0;

	werase(win);

	wattron(win, COLOR_PAIR(border_cp));
	box(win, 0, 0);
	wattroff(win, COLOR_PAIR(border_cp));

	if (!node) {
		wattron(win, COLOR_PAIR(CP_TITLE) | A_BOLD);
		mvwprintw(win, 0, 2, " Details ");
		wattroff(win, COLOR_PAIR(CP_TITLE) | A_BOLD);
		mvwprintw(win, 2, 2, "No matching USB or Type-C devices.");
		wnoutrefresh(win);
		return 0;
	}

	detail_kv(&ctx, "Node Type:", "%s", usbrep_node_type_str(node->type));
	if (node->state == USBREP_STATE_NEW) {
		time_t elapsed = usbrep_monotonic_sec() - node->state_since;
		time_t left = (elapsed < USBREP_NEW_HIGHLIGHT_S) ?
			      (USBREP_NEW_HIGHLIGHT_S - elapsed) : 0;

		detail_kv(&ctx, "Status:", "Newly connected (%lds)",
			  (long)left);
	} else if (node->state == USBREP_STATE_DISCONNECTED) {
		detail_kv(&ctx, "Status:", "Unplugged (cached; not probing)");
	}
	detail_kv(&ctx, "Sysfs ID:", "%s", node->id);
	if (node->sysfs_path[0])
		detail_kv(&ctx, "Sysfs Path:", "%s", node->sysfs_path);

	switch (node->type) {
	case USBREP_NODE_USB_BUS:
	case USBREP_NODE_USB_HUB:
	case USBREP_NODE_USB_DEVICE:
		draw_usb_details(&ctx, &node->data.usb);
		break;
	case USBREP_NODE_USB_INTERFACE:
		draw_iface_details(&ctx, &node->data.iface);
		break;
	case USBREP_NODE_TYPEC_PORT:
		draw_typec_port_details(&ctx, &node->data.typec_port);
		break;
	case USBREP_NODE_TYPEC_CABLE:
		draw_cable_details(&ctx, &node->data.cable);
		break;
	case USBREP_NODE_TYPEC_PARTNER:
		draw_partner_details(&ctx, &node->data.partner);
		break;
	case USBREP_NODE_TYPEC_PDO:
		draw_pdo_details(&ctx, &node->data.pdo);
		break;
	case USBREP_NODE_TYPEC_ALTMODE:
		draw_altmode_details(&ctx, &node->data.altmode);
		break;
	case USBREP_NODE_USB4_DOMAIN:
	case USBREP_NODE_USB4_ROUTER:
	case USBREP_NODE_USB4_RETIMER:
		draw_usb4_details(&ctx, node);
		break;
	case USBREP_NODE_POWER_SUPPLY:
		draw_psy_details(&ctx, &node->data.psy);
		break;
	case USBREP_NODE_EXTCON:
		draw_extcon_details(&ctx, &node->data.extcon);
		break;
	case USBREP_NODE_GROUP:
		detail_section(&ctx, "Overview");
		detail_kv(&ctx, "Children:", "%zu", node->nr_children);
		detail_kv(&ctx, "Tip:",
			  "Use → to expand, / to search, e to export.");
		break;
	default:
		break;
	}

	visible_h = ctx.max_y - 3;
	wattron(win, COLOR_PAIR(CP_TITLE) | A_BOLD);
	if (visible_h > 0 && ctx.line > visible_h)
		mvwprintw(win, 0, 2, " Details (%d/%d) ",
			  ctx.scroll + 1, ctx.line);
	else
		mvwprintw(win, 0, 2, " Details ");
	wattroff(win, COLOR_PAIR(CP_TITLE) | A_BOLD);

	wnoutrefresh(win);
	return ctx.line;
}
