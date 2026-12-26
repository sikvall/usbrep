/* SPDX-License-Identifier: MIT */
/*
 * sysfs_util.c - Shared sysfs reading, node lifecycle, and formatting helpers
 */

#include "sysfs_util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void trim_whitespace(char *s)
{
	char *start = s;
	size_t len;

	while (*start && isspace((unsigned char)*start))
		start++;

	if (start != s)
		memmove(s, start, strlen(start) + 1);

	len = strlen(s);
	while (len > 0 && isspace((unsigned char)s[len - 1]))
		s[--len] = '\0';
}

bool sysfs_read_str(const char *dir, const char *attr, char *buf, size_t len)
{
	char path[USBREP_PATH_MAX];
	FILE *fp;
	size_t n;

	if (!buf || len == 0)
		return false;

	buf[0] = '\0';
	if (snprintf(path, sizeof(path), "%s/%s",
		     dir, attr) >= (int)sizeof(path))
		return false;

	fp = fopen(path, "r");
	if (!fp)
		return false;

	n = fread(buf, 1, len - 1, fp);
	fclose(fp);

	buf[n] = '\0';
	trim_whitespace(buf);
	return buf[0] != '\0';
}

bool sysfs_read_long(const char *dir, const char *attr, long *out)
{
	char buf[USBREP_STR_SHORT];
	char *end = NULL;
	long val;

	if (!sysfs_read_str(dir, attr, buf, sizeof(buf)))
		return false;

	errno = 0;
	val = strtol(buf, &end, 10);
	if (errno != 0 || end == buf)
		return false;

	*out = val;
	return true;
}

bool sysfs_read_int(const char *dir, const char *attr, int *out)
{
	long val;

	if (!sysfs_read_long(dir, attr, &val))
		return false;

	*out = (int)val;
	return true;
}

bool sysfs_read_hex32(const char *dir, const char *attr, uint32_t *out)
{
	char buf[USBREP_STR_SHORT];
	char *end = NULL;
	unsigned long val;

	if (!sysfs_read_str(dir, attr, buf, sizeof(buf)))
		return false;

	errno = 0;
	val = strtoul(buf, &end, 16);
	if (errno != 0 || end == buf)
		return false;

	*out = (uint32_t)val;
	return true;
}

bool sysfs_read_link_base(const char *dir, const char *attr,
			  char *buf, size_t len)
{
	char path[USBREP_PATH_MAX];
	char target[USBREP_PATH_MAX];
	const char *base;
	ssize_t n;

	if (!buf || len == 0)
		return false;

	buf[0] = '\0';
	if (snprintf(path, sizeof(path), "%s/%s",
		     dir, attr) >= (int)sizeof(path))
		return false;

	n = readlink(path, target, sizeof(target) - 1);
	if (n <= 0)
		return false;

	target[n] = '\0';
	base = strrchr(target, '/');
	snprintf(buf, len, "%.*s", (int)(len - 1), base ? base + 1 : target);
	return true;
}

bool sysfs_is_dir(const char *path)
{
	struct stat st;

	if (stat(path, &st) != 0)
		return false;

	return S_ISDIR(st.st_mode);
}

/*
 * Natural comparison so "usb2" sorts before "usb10" and "3-4" before "3-10".
 */
static int natural_cmp(const char *a, const char *b)
{
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			unsigned long na = strtoul(a, (char **)&a, 10);
			unsigned long nb = strtoul(b, (char **)&b, 10);

			if (na != nb)
				return (na < nb) ? -1 : 1;
			continue;
		}
		if (*a != *b)
			return ((unsigned char)*a < (unsigned char)*b) ? -1 : 1;
		a++;
		b++;
	}

	return ((unsigned char)*a - (unsigned char)*b);
}

static int node_ptr_cmp(const void *pa, const void *pb)
{
	const struct usbrep_node *a = *(const struct usbrep_node *const *)pa;
	const struct usbrep_node *b = *(const struct usbrep_node *const *)pb;

	if (a->type != b->type)
		return (int)a->type - (int)b->type;

	return natural_cmp(a->id, b->id);
}

struct usbrep_node *node_create(enum usbrep_node_type type,
				const char *id, const char *sysfs_path)
{
	struct usbrep_node *node;

	node = calloc(1, sizeof(*node));
	if (!node)
		return NULL;

	node->type = type;
	if (id)
		snprintf(node->id, sizeof(node->id), "%s", id);
	if (sysfs_path)
		snprintf(node->sysfs_path, sizeof(node->sysfs_path),
			 "%s", sysfs_path);

	return node;
}

int node_add_child(struct usbrep_node *parent, struct usbrep_node *child)
{
	struct usbrep_node **tmp;
	size_t new_cap;

	if (parent->nr_children == parent->cap_children) {
		new_cap = parent->cap_children ? parent->cap_children * 2 : 8;
		tmp = realloc(parent->children, new_cap * sizeof(*tmp));
		if (!tmp)
			return -ENOMEM;
		parent->children = tmp;
		parent->cap_children = new_cap;
	}

	parent->children[parent->nr_children++] = child;
	child->parent = parent;
	return 0;
}

void node_sort_children(struct usbrep_node *parent)
{
	if (parent->nr_children > 1) {
		qsort(parent->children, parent->nr_children,
		      sizeof(*parent->children), node_ptr_cmp);
	}
}

void node_free_recursive(struct usbrep_node *node)
{
	size_t i;

	if (!node)
		return;

	for (i = 0; i < node->nr_children; i++)
		node_free_recursive(node->children[i]);

	free(node->children);
	free(node);
}

const char *usbrep_node_type_str(enum usbrep_node_type type)
{
	switch (type) {
	case USBREP_NODE_ROOT:
		return "Root";
	case USBREP_NODE_GROUP:
		return "Section";
	case USBREP_NODE_USB_BUS:
		return "USB Host Controller / Root Hub";
	case USBREP_NODE_USB_HUB:
		return "USB Hub";
	case USBREP_NODE_USB_DEVICE:
		return "USB Device";
	case USBREP_NODE_USB_INTERFACE:
		return "USB Interface";
	case USBREP_NODE_TYPEC_PORT:
		return "USB Type-C Port";
	case USBREP_NODE_TYPEC_CABLE:
		return "USB-C Cable";
	case USBREP_NODE_TYPEC_PLUG:
		return "USB-C Cable Plug (E-Marker)";
	case USBREP_NODE_TYPEC_PARTNER:
		return "USB-C Partner";
	case USBREP_NODE_TYPEC_PDO:
		return "USB Power Delivery Profile (PDO)";
	case USBREP_NODE_TYPEC_ALTMODE:
		return "USB-C Alternate Mode";
	case USBREP_NODE_USB4_DOMAIN:
		return "USB4 / Thunderbolt Domain";
	case USBREP_NODE_USB4_ROUTER:
		return "USB4 / Thunderbolt Router";
	case USBREP_NODE_USB4_RETIMER:
		return "USB4 / Thunderbolt Retimer";
	case USBREP_NODE_POWER_SUPPLY:
		return "Power Supply";
	case USBREP_NODE_EXTCON:
		return "Extcon Cable / Charger Detector";
	}

	return "Unknown";
}

const char *usbrep_usb_class_str(uint8_t cls)
{
	switch (cls) {
	case 0x00: return "Defined at Interface level";
	case 0x01: return "Audio";
	case 0x02: return "Communications & CDC Control";
	case 0x03: return "HID (Human Interface Device)";
	case 0x05: return "Physical";
	case 0x06: return "Image";
	case 0x07: return "Printer";
	case 0x08: return "Mass Storage";
	case 0x09: return "Hub";
	case 0x0a: return "CDC-Data";
	case 0x0b: return "Smart Card";
	case 0x0d: return "Content Security";
	case 0x0e: return "Video";
	case 0x0f: return "Personal Healthcare";
	case 0x10: return "Audio/Video Devices";
	case 0x11: return "Billboard Device";
	case 0x12: return "USB Type-C Bridge";
	case 0xdc: return "Diagnostic Device";
	case 0xe0: return "Wireless Controller";
	case 0xef: return "Miscellaneous";
	case 0xfe: return "Application Specific";
	case 0xff: return "Vendor Specific";
	default:   return "Unknown";
	}
}

void usbrep_speed_str(const char *speed, char *buf, size_t len)
{
	if (!speed || !speed[0]) {
		snprintf(buf, len, "Unknown");
		return;
	}

	if (strcmp(speed, "1.5") == 0)
		snprintf(buf, len, "1.5 Mbps (USB 1.0 Low Speed)");
	else if (strcmp(speed, "12") == 0)
		snprintf(buf, len, "12 Mbps (USB 1.1 Full Speed)");
	else if (strcmp(speed, "480") == 0)
		snprintf(buf, len, "480 Mbps (USB 2.0 High Speed)");
	else if (strcmp(speed, "5000") == 0)
		snprintf(buf, len, "5 Gbps (USB 3.2 Gen 1)");
	else if (strcmp(speed, "10000") == 0)
		snprintf(buf, len, "10 Gbps (USB 3.2 Gen 2)");
	else if (strcmp(speed, "20000") == 0)
		snprintf(buf, len, "20 Gbps (USB 3.2 Gen 2x2)");
	else if (strcmp(speed, "40000") == 0)
		snprintf(buf, len, "40 Gbps (USB4 Gen 3x2)");
	else if (strcmp(speed, "80000") == 0)
		snprintf(buf, len, "80 Gbps (USB4 Gen 4)");
	else
		snprintf(buf, len, "%s Mbps", speed);
}
