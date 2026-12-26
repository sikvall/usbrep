/* SPDX-License-Identifier: MIT */
/*
 * usb4.c - Linux /sys/bus/thunderbolt/devices USB4 & Thunderbolt scanner
 */

#include "sysfs_util.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_usb4_child_name(const char *parent_id, const char *name)
{
	size_t plen = strlen(parent_id);

	/* Retimers: "<parent>:<port>.<idx>" */
	if (strncmp(name, parent_id, plen) == 0 && name[plen] == ':')
		return true;

	/* Downstream routers under "0-0" are "0-1", "0-3", etc. */
	if (plen >= 3 && strcmp(parent_id + plen - 2, "-0") == 0) {
		size_t dom_len = plen - 1;

		if (strncmp(name, parent_id, dom_len) == 0 &&
		    isdigit((unsigned char)name[dom_len]) &&
		    strcmp(name, parent_id) != 0 &&
		    strchr(name, ':') == NULL &&
		    strchr(name, '.') == NULL)
			return true;
	}

	return false;
}

static struct usbrep_node *scan_usb4_dir(struct usbrep_tree *tree,
					 const char *dev_id,
					 const char *dev_dir,
					 bool is_retimer)
{
	struct usbrep_node *node;
	struct usbrep_usb4_info *info;
	enum usbrep_node_type type;
	uint32_t hex = 0;
	DIR *dir;
	struct dirent *ent;

	type = is_retimer ? USBREP_NODE_USB4_RETIMER : USBREP_NODE_USB4_ROUTER;
	node = node_create(type, dev_id, dev_dir);
	if (!node)
		return NULL;

	node->expanded = !is_retimer;
	info = &node->data.usb4;
	info->authorized = -1;
	info->iommu_dma_protection = -1;
	info->deauthorization = -1;

	if (sysfs_read_hex32(dev_dir, "vendor", &hex))
		info->vendor_id = (uint16_t)hex;
	if (sysfs_read_hex32(dev_dir, "device", &hex))
		info->device_id = (uint16_t)hex;

	sysfs_read_int(dev_dir, "generation", &info->generation);
	sysfs_read_int(dev_dir, "authorized", &info->authorized);
	sysfs_read_int(dev_dir, "rx_lanes", &info->rx_lanes);
	sysfs_read_int(dev_dir, "tx_lanes", &info->tx_lanes);

	sysfs_read_str(dev_dir, "vendor_name",
		       info->vendor_name, sizeof(info->vendor_name));
	sysfs_read_str(dev_dir, "device_name",
		       info->device_name, sizeof(info->device_name));
	sysfs_read_str(dev_dir, "nvm_version",
		       info->nvm_version, sizeof(info->nvm_version));
	sysfs_read_str(dev_dir, "rx_speed",
		       info->rx_speed, sizeof(info->rx_speed));
	sysfs_read_str(dev_dir, "tx_speed",
		       info->tx_speed, sizeof(info->tx_speed));
	sysfs_read_str(dev_dir, "unique_id",
		       info->unique_id, sizeof(info->unique_id));

	if (is_retimer) {
		snprintf(node->label, sizeof(node->label),
			 "Retimer %.24s  [%04x:%04x]%s%.16s",
			 dev_id, info->vendor_id, info->device_id,
			 info->nvm_version[0] ? " NVM " : "",
			 info->nvm_version);
	} else {
		snprintf(node->label, sizeof(node->label),
			 "%.16s  %.32s %.32s  [Gen%d %04x:%04x]",
			 dev_id,
			 info->vendor_name[0] ? info->vendor_name : "USB4",
			 info->device_name[0] ? info->device_name : "Router",
			 info->generation, info->vendor_id, info->device_id);
	}

	tree->nr_usb4_devices++;

	dir = opendir(dev_dir);
	if (!dir)
		return node;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];
		struct usbrep_node *child;
		bool child_retimer;

		if (ent->d_name[0] == '.')
			continue;
		if (!is_usb4_child_name(dev_id, ent->d_name))
			continue;
		if (snprintf(sub, sizeof(sub), "%s/%s",
			     dev_dir, ent->d_name) >= (int)sizeof(sub))
			continue;
		if (!sysfs_is_dir(sub))
			continue;

		child_retimer = (strchr(ent->d_name, ':') != NULL);
		child = scan_usb4_dir(tree, ent->d_name, sub, child_retimer);
		if (child && node_add_child(node, child) != 0)
			node_free_recursive(child);
	}

	closedir(dir);
	node_sort_children(node);
	return node;
}

static bool is_usb4_domain_name(const char *name)
{
	size_t i;

	if (strncmp(name, "domain", 6) != 0 || !name[6])
		return false;
	for (i = 6; name[i]; i++) {
		if (!isdigit((unsigned char)name[i]))
			return false;
	}
	return true;
}

static bool is_usb4_host_router_name(const char *name)
{
	size_t nlen = strlen(name);

	if (nlen < 3 || strcmp(name + nlen - 2, "-0") != 0)
		return false;
	if (!isdigit((unsigned char)name[0]))
		return false;
	if (strchr(name, ':') != NULL)
		return false;
	return true;
}

static bool group_has_child_id(const struct usbrep_node *group, const char *id)
{
	size_t i;

	for (i = 0; i < group->nr_children; i++) {
		if (strcmp(group->children[i]->id, id) == 0)
			return true;
	}
	return false;
}

static bool parse_usb4_index(const char *s, unsigned long *idx, const char *tail)
{
	char *end = NULL;
	unsigned long val;

	if (!s || !s[0])
		return false;
	val = strtoul(s, &end, 10);
	if (end == s)
		return false;
	if (tail) {
		if (strcmp(end, tail) != 0)
			return false;
	} else if (*end != '\0') {
		return false;
	}
	*idx = val;
	return true;
}

static struct usbrep_node *scan_usb4_domain(struct usbrep_tree *tree,
					    const char *domain_id,
					    const char *domain_dir)
{
	struct usbrep_node *node;
	struct usbrep_usb4_info *info;
	char router_id[USBREP_STR_SHORT];
	char router_dir[USBREP_PATH_MAX];
	struct usbrep_node *router;
	unsigned long domain_idx = 0;

	node = node_create(USBREP_NODE_USB4_DOMAIN, domain_id, domain_dir);
	if (!node)
		return NULL;

	node->expanded = true;
	info = &node->data.usb4;
	info->authorized = -1;
	info->iommu_dma_protection = -1;
	info->deauthorization = -1;

	sysfs_read_str(domain_dir, "security",
		       info->security, sizeof(info->security));
	sysfs_read_int(domain_dir, "iommu_dma_protection",
		       &info->iommu_dma_protection);
	sysfs_read_int(domain_dir, "deauthorization",
		       &info->deauthorization);

	snprintf(node->label, sizeof(node->label),
		 "%.16s  [security %.16s | IOMMU DMA %s]",
		 domain_id,
		 info->security[0] ? info->security : "unknown",
		 info->iommu_dma_protection > 0 ? "on" :
		 (info->iommu_dma_protection == 0 ? "off" : "n/a"));

	tree->nr_usb4_devices++;

	if (parse_usb4_index(domain_id + 6, &domain_idx, NULL)) {
		snprintf(router_id, sizeof(router_id), "%lu-0", domain_idx);
		if (snprintf(router_dir, sizeof(router_dir), "%s/%s",
			     domain_dir, router_id) < (int)sizeof(router_dir) &&
		    sysfs_is_dir(router_dir)) {
			router = scan_usb4_dir(tree, router_id, router_dir,
					       false);
			if (router && node_add_child(node, router) != 0)
				node_free_recursive(router);
		} else if (snprintf(router_dir, sizeof(router_dir), "%s/%s",
				    SYSFS_USB4_ROOT, router_id) <
			   (int)sizeof(router_dir) &&
			   sysfs_is_dir(router_dir)) {
			router = scan_usb4_dir(tree, router_id, router_dir,
					       false);
			if (router && node_add_child(node, router) != 0)
				node_free_recursive(router);
		}
	}

	return node;
}

void scan_usb4_group(struct usbrep_tree *tree, struct usbrep_node *group)
{
	DIR *dir;
	struct dirent *ent;
	bool have_domain = false;

	dir = opendir(SYSFS_USB4_ROOT);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char domain_dir[USBREP_PATH_MAX];
		struct usbrep_node *domain;

		if (!is_usb4_domain_name(ent->d_name))
			continue;
		if (snprintf(domain_dir, sizeof(domain_dir), "%s/%s",
			     SYSFS_USB4_ROOT,
			     ent->d_name) >= (int)sizeof(domain_dir))
			continue;
		if (!sysfs_is_dir(domain_dir))
			continue;

		domain = scan_usb4_domain(tree, ent->d_name, domain_dir);
		if (domain && node_add_child(group, domain) == 0)
			have_domain = true;
		else if (domain)
			node_free_recursive(domain);
	}

	rewinddir(dir);
	while ((ent = readdir(dir)) != NULL) {
		char router_dir[USBREP_PATH_MAX];
		char domain_id[USBREP_STR_SHORT];
		struct usbrep_node *router;
		unsigned long domain_idx = 0;

		if (!is_usb4_host_router_name(ent->d_name))
			continue;
		if (have_domain &&
		    parse_usb4_index(ent->d_name, &domain_idx, "-0")) {
			snprintf(domain_id, sizeof(domain_id),
				 "domain%lu", domain_idx);
			if (group_has_child_id(group, domain_id))
				continue;
		}
		if (snprintf(router_dir, sizeof(router_dir), "%s/%s",
			     SYSFS_USB4_ROOT,
			     ent->d_name) >= (int)sizeof(router_dir))
			continue;
		if (!sysfs_is_dir(router_dir))
			continue;

		router = scan_usb4_dir(tree, ent->d_name, router_dir, false);
		if (router && node_add_child(group, router) != 0)
			node_free_recursive(router);
	}

	closedir(dir);
	node_sort_children(group);
}
