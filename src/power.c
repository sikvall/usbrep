/* SPDX-License-Identifier: MIT */
/*
 * power.c - Universal USB/PD/QC power_supply, battery, and extcon telemetry
 *
 * Scans /sys/class/power_supply/ (USB, PD, PPS, QC/DCP, TCPM, UCSI, and
 * system batteries for live wattage context) plus /sys/class/extcon/
 * without requiring root privileges.
 */

#include "sysfs_util.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SYSFS_EXTCON_ROOT	"/sys/class/extcon"
#define PSY_TEMP_UNSET		(-9999)

static void read_psy_hwmon(const char *psy_dir, struct usbrep_psy_info *info)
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

static void detect_psy_protocol(struct usbrep_psy_info *info)
{
	if (info->is_battery) {
		snprintf(info->protocol, sizeof(info->protocol),
			 "System Battery");
	} else if (strcmp(info->psy_type, "Mains") == 0) {
		snprintf(info->protocol, sizeof(info->protocol), "AC Mains");
	} else if (strcmp(info->psy_type, "UPS") == 0) {
		snprintf(info->protocol, sizeof(info->protocol), "UPS");
	} else if (strstr(info->usb_type, "[PD_PPS]") != NULL) {
		snprintf(info->protocol, sizeof(info->protocol), "USB-PD PPS");
	} else if (strstr(info->usb_type, "[PD]") != NULL ||
		   strncmp(info->psy_type, "USB_PD", 6) == 0) {
		snprintf(info->protocol, sizeof(info->protocol), "USB-PD");
	} else if (strstr(info->usb_type, "[DCP]") != NULL ||
		   strcmp(info->psy_type, "USB_DCP") == 0 ||
		   strcasecmp(info->charge_type, "Fast") == 0) {
		snprintf(info->protocol, sizeof(info->protocol),
			 "QC / Fast Charge");
	} else if (strstr(info->usb_type, "[CDP]") != NULL ||
		   strcmp(info->psy_type, "USB_CDP") == 0) {
		snprintf(info->protocol, sizeof(info->protocol), "USB CDP");
	} else if (strstr(info->usb_type, "[SDP]") != NULL) {
		snprintf(info->protocol, sizeof(info->protocol), "USB SDP");
	} else {
		snprintf(info->protocol, sizeof(info->protocol),
			 "%.48s", info->psy_type);
	}
}

static void read_psy_attrs(const char *psy_dir, struct usbrep_psy_info *info,
			   bool is_battery)
{
	int flag = 0;
	long power_now_uw = 0;
	long mag_ua;
	char mfg[USBREP_STR_SHORT] = "";
	char mdl[USBREP_STR_SHORT] = "";

	memset(info, 0, sizeof(*info));
	info->is_battery = is_battery;
	info->capacity = -1;
	info->cycle_count = -1;
	info->temp_decideg_c = PSY_TEMP_UNSET;

	sysfs_read_str(psy_dir, "type", info->psy_type, sizeof(info->psy_type));
	sysfs_read_str(psy_dir, "status", info->status, sizeof(info->status));
	sysfs_read_str(psy_dir, "usb_type",
		       info->usb_type, sizeof(info->usb_type));
	sysfs_read_str(psy_dir, "charge_type",
		       info->charge_type, sizeof(info->charge_type));

	if (is_battery) {
		if (sysfs_read_int(psy_dir, "present", &flag))
			info->online = (flag != 0);
		sysfs_read_int(psy_dir, "capacity", &info->capacity);
		sysfs_read_int(psy_dir, "cycle_count", &info->cycle_count);
		sysfs_read_str(psy_dir, "manufacturer", mfg, sizeof(mfg));
		sysfs_read_str(psy_dir, "model_name", mdl, sizeof(mdl));
		if (mfg[0] || mdl[0])
			snprintf(info->model, sizeof(info->model),
				 "%.56s%s%.56s", mfg,
				 (mfg[0] && mdl[0]) ? " " : "", mdl);
	} else {
		if (sysfs_read_int(psy_dir, "online", &flag))
			info->online = (flag != 0);
	}

	sysfs_read_long(psy_dir, "voltage_now", &info->voltage_now_uv);
	sysfs_read_long(psy_dir, "voltage_min", &info->voltage_min_uv);
	sysfs_read_long(psy_dir, "voltage_max", &info->voltage_max_uv);
	sysfs_read_long(psy_dir, "current_now", &info->current_now_ua);
	sysfs_read_long(psy_dir, "current_max", &info->current_max_ua);
	sysfs_read_long(psy_dir, "input_current_limit",
			&info->input_curr_lim_ua);
	sysfs_read_long(psy_dir, "input_voltage_limit",
			&info->input_volt_lim_uv);
	sysfs_read_long(psy_dir, "power_now", &power_now_uw);
	sysfs_read_int(psy_dir, "temp", &info->temp_decideg_c);

	read_psy_hwmon(psy_dir, info);
	detect_psy_protocol(info);

	info->is_sourcing = (strcmp(info->status, "Discharging") == 0);
	mag_ua = labs(info->current_now_ua);
	info->current_now_ua = info->is_sourcing ? -mag_ua : mag_ua;

	if (info->voltage_now_uv > 0 && mag_ua > 0) {
		double v = info->voltage_now_uv / 1000000.0;
		double a = info->current_now_ua / 1000000.0;

		info->power_watts = v * a;
	} else if (power_now_uw != 0) {
		double w = labs(power_now_uw) / 1000000.0;

		info->power_watts = info->is_sourcing ? -w : w;
		if (info->voltage_now_uv > 0 && mag_ua == 0) {
			double v = info->voltage_now_uv / 1000000.0;

			info->current_now_ua =
				(long)((info->power_watts / v) * 1000000.0);
		}
	}

	if (info->voltage_max_uv > 0 && info->current_max_ua > 0) {
		double vmax = info->voltage_max_uv / 1000000.0;
		double imax = info->current_max_ua / 1000000.0;

		info->max_power_watts = vmax * imax;
	}
}

static void format_psy_label(struct usbrep_node *node)
{
	const struct usbrep_psy_info *p = &node->data.psy;

	if (p->is_battery) {
		if (p->power_watts != 0.0 || p->voltage_now_uv > 0) {
			snprintf(node->label, sizeof(node->label),
				 "%.24s  [%d%% | %.16s | %.2fV %.1fW]",
				 node->id, p->capacity >= 0 ? p->capacity : 0,
				 p->status[0] ? p->status : "?",
				 p->voltage_now_uv / 1000000.0,
				 p->power_watts);
		} else {
			snprintf(node->label, sizeof(node->label),
				 "%.24s  [%d%% | %.16s]",
				 node->id, p->capacity >= 0 ? p->capacity : 0,
				 p->status[0] ? p->status : "?");
		}
		return;
	}

	if (p->voltage_now_uv > 0 && p->current_now_ua != 0) {
		snprintf(node->label, sizeof(node->label),
			 "%.36s  [%.16s | %.1fV %.2fA (%.1fW)]",
			 node->id, p->protocol,
			 p->voltage_now_uv / 1000000.0,
			 p->current_now_ua / 1000000.0,
			 p->power_watts);
	} else if (p->voltage_now_uv > 0) {
		snprintf(node->label, sizeof(node->label),
			 "%.36s  [%.16s | %.1fV]",
			 node->id, p->protocol,
			 p->voltage_now_uv / 1000000.0);
	} else if (p->current_now_ua != 0) {
		snprintf(node->label, sizeof(node->label),
			 "%.36s  [%.16s | %.2fA (V n/a)]",
			 node->id, p->protocol,
			 p->current_now_ua / 1000000.0);
	} else {
		snprintf(node->label, sizeof(node->label),
			 "%.36s  [%.16s | %.16s]",
			 node->id, p->protocol,
			 p->online ? (p->status[0] ? p->status : "Online") :
				     "Offline");
	}
}

static void read_extcon_cables(const char *ext_dir, char *out, size_t out_len)
{
	DIR *dir;
	struct dirent *ent;
	size_t used = 0;

	out[0] = '\0';
	dir = opendir(ext_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char cdir[USBREP_PATH_MAX];
		char cname[USBREP_STR_SHORT];
		int state = 0;
		int n;

		if (strncmp(ent->d_name, "cable.", 6) != 0)
			continue;
		if (snprintf(cdir, sizeof(cdir), "%s/%s",
			     ext_dir, ent->d_name) >= (int)sizeof(cdir))
			continue;
		if (!sysfs_read_int(cdir, "state", &state) || state == 0)
			continue;
		if (!sysfs_read_str(cdir, "name", cname, sizeof(cname)))
			continue;

		n = snprintf(out + used, out_len - used, "%s%s",
			     used > 0 ? ", " : "", cname);
		if (n < 0 || (size_t)n >= out_len - used)
			break;
		used += (size_t)n;
	}

	closedir(dir);
}

static void scan_extcon_devices(struct usbrep_tree *tree,
				struct usbrep_node *group)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(SYSFS_EXTCON_ROOT);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char ext_dir[USBREP_PATH_MAX];
		struct usbrep_node *node;
		struct usbrep_extcon_info *info;

		if (ent->d_name[0] == '.')
			continue;
		if (snprintf(ext_dir, sizeof(ext_dir), "%s/%s",
			     SYSFS_EXTCON_ROOT,
			     ent->d_name) >= (int)sizeof(ext_dir))
			continue;
		if (!sysfs_is_dir(ext_dir))
			continue;

		node = node_create(USBREP_NODE_EXTCON, ent->d_name, ext_dir);
		if (!node)
			continue;

		info = &node->data.extcon;
		sysfs_read_str(ext_dir, "name",
			       info->name, sizeof(info->name));
		read_extcon_cables(ext_dir, info->active_cables,
				   sizeof(info->active_cables));

		snprintf(node->label, sizeof(node->label),
			 "Extcon %.24s  [%.80s]",
			 info->name[0] ? info->name : ent->d_name,
			 info->active_cables[0] ?
				info->active_cables : "no active cables");

		if (node_add_child(group, node) == 0)
			tree->nr_power_nodes++;
		else
			node_free_recursive(node);
	}

	closedir(dir);
}

void usbrep_power_hist_push(struct usbrep_power_hist *hist, long voltage_uv,
			    long current_ua, double watts)
{
	if (!hist)
		return;

	hist->voltage_uv[hist->head] = voltage_uv;
	hist->current_ua[hist->head] = current_ua;
	hist->watts[hist->head] = (float)watts;
	hist->head = (hist->head + 1) % USBREP_POWER_HIST;
	if (hist->nr < USBREP_POWER_HIST)
		hist->nr++;
}

void usbrep_power_hist_sparkline(const struct usbrep_power_hist *hist,
				 char *buf, size_t len)
{
	static const char *const glyphs[] = {
		"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"
	};
	unsigned int i;
	unsigned int start;
	double min_w = 0.0;
	double max_w = 0.0;
	double span;
	size_t used = 0;

	if (!buf || len == 0)
		return;
	buf[0] = '\0';
	if (!hist || hist->nr == 0)
		return;

	usbrep_power_hist_watts_range(hist, &min_w, &max_w);
	span = max_w - min_w;
	start = (hist->nr < USBREP_POWER_HIST) ? 0 : hist->head;

	for (i = 0; i < hist->nr; i++) {
		unsigned int idx = (start + i) % USBREP_POWER_HIST;
		int level = 0;
		int n;

		if (span > 0.0001) {
			level = (int)(((hist->watts[idx] - min_w) / span) *
				      7.0 + 0.5);
			if (level < 0)
				level = 0;
			if (level > 7)
				level = 7;
		} else if (hist->watts[idx] != 0.0f) {
			level = 4;
		}

		n = snprintf(buf + used, len - used, "%s", glyphs[level]);
		if (n < 0 || (size_t)n >= len - used)
			break;
		used += (size_t)n;
	}
}

bool usbrep_power_hist_watts_range(const struct usbrep_power_hist *hist,
				   double *min_w, double *max_w)
{
	unsigned int i;
	unsigned int start;
	double lo;
	double hi;

	if (!hist || hist->nr == 0)
		return false;

	start = (hist->nr < USBREP_POWER_HIST) ? 0 : hist->head;
	lo = hist->watts[start];
	hi = hist->watts[start];
	for (i = 1; i < hist->nr; i++) {
		unsigned int idx = (start + i) % USBREP_POWER_HIST;
		double w = hist->watts[idx];

		if (w < lo)
			lo = w;
		if (w > hi)
			hi = w;
	}

	if (min_w)
		*min_w = lo;
	if (max_w)
		*max_w = hi;
	return true;
}

void scan_power_group(struct usbrep_tree *tree, struct usbrep_node *group)
{
	DIR *dir;
	struct dirent *ent;

	dir = opendir(SYSFS_PSY_ROOT);
	if (dir) {
		while ((ent = readdir(dir)) != NULL) {
			char psy_dir[USBREP_PATH_MAX];
			char ptype[USBREP_STR_SHORT];
			struct usbrep_node *node;
			bool is_bat;

			if (ent->d_name[0] == '.')
				continue;
			if (snprintf(psy_dir, sizeof(psy_dir), "%s/%s",
				     SYSFS_PSY_ROOT,
				     ent->d_name) >= (int)sizeof(psy_dir))
				continue;
			if (!sysfs_is_dir(psy_dir))
				continue;
			if (!sysfs_read_str(psy_dir, "type",
					    ptype, sizeof(ptype)))
				continue;

			is_bat = (strcmp(ptype, "Battery") == 0);
			if (!is_bat && strncmp(ptype, "USB", 3) != 0 &&
			    strcmp(ptype, "Mains") != 0 &&
			    strcmp(ptype, "UPS") != 0)
				continue;

			node = node_create(USBREP_NODE_POWER_SUPPLY,
					   ent->d_name, psy_dir);
			if (!node)
				continue;

			read_psy_attrs(psy_dir, &node->data.psy, is_bat);
			usbrep_power_hist_push(&node->data.psy.hist,
					       node->data.psy.voltage_now_uv,
					       node->data.psy.current_now_ua,
					       node->data.psy.power_watts);
			format_psy_label(node);

			if (node_add_child(group, node) == 0)
				tree->nr_power_nodes++;
			else
				node_free_recursive(node);
		}
		closedir(dir);
	}

	scan_extcon_devices(tree, group);
	node_sort_children(group);
}

bool refresh_power_node(struct usbrep_node *node)
{
	if (!node || node->state == USBREP_STATE_DISCONNECTED ||
	    !node->sysfs_path[0])
		return false;

	if (node->type == USBREP_NODE_POWER_SUPPLY) {
		struct usbrep_psy_info prev = node->data.psy;
		struct usbrep_psy_info *cur = &node->data.psy;

		read_psy_attrs(node->sysfs_path, cur, prev.is_battery);
		cur->hist = prev.hist;
		usbrep_power_hist_push(&cur->hist, cur->voltage_now_uv,
				       cur->current_now_ua, cur->power_watts);
		if (cur->online != prev.online ||
		    cur->voltage_now_uv != prev.voltage_now_uv ||
		    cur->current_now_ua != prev.current_now_ua ||
		    cur->power_watts != prev.power_watts ||
		    cur->capacity != prev.capacity ||
		    strcmp(cur->status, prev.status) != 0) {
			format_psy_label(node);
			return true;
		}
	} else if (node->type == USBREP_NODE_EXTCON) {
		char prev_cables[USBREP_STR_LONG];
		struct usbrep_extcon_info *info = &node->data.extcon;

		snprintf(prev_cables, sizeof(prev_cables), "%s",
			 info->active_cables);
		read_extcon_cables(node->sysfs_path, info->active_cables,
				   sizeof(info->active_cables));
		if (strcmp(prev_cables, info->active_cables) != 0) {
			snprintf(node->label, sizeof(node->label),
				 "Extcon %.24s  [%.80s]",
				 info->name[0] ? info->name : node->id,
				 info->active_cables[0] ?
					info->active_cables :
					"no active cables");
			return true;
		}
	}

	return false;
}
