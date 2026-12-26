/* SPDX-License-Identifier: MIT */
/*
 * tree.c - Top-level USB/Type-C/USB4 tree scan, stateful merge, and timers
 */

#include "sysfs_util.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int usbrep_tree_scan(struct usbrep_tree *tree)
{
	struct usbrep_node *root = NULL;
	struct usbrep_node *typec_group = NULL;
	struct usbrep_node *power_group = NULL;
	struct usbrep_node *usb4_group = NULL;
	struct usbrep_node *usb_group = NULL;
	int ret = -ENOMEM;

	memset(tree, 0, sizeof(*tree));

	root = node_create(USBREP_NODE_ROOT, "root", NULL);
	if (!root)
		goto err_free;
	root->expanded = true;

	typec_group = node_create(USBREP_NODE_GROUP, "typec", SYSFS_TYPEC_ROOT);
	if (!typec_group)
		goto err_free;
	typec_group->expanded = true;
	scan_typec_group(tree, typec_group);
	snprintf(typec_group->label, sizeof(typec_group->label),
		 "USB-C Ports & Cables (%zu ports, %zu cables)",
		 tree->nr_typec_ports, tree->nr_cables);
	if (node_add_child(root, typec_group) != 0)
		goto err_free;
	typec_group = NULL;

	power_group = node_create(USBREP_NODE_GROUP, "power", SYSFS_PSY_ROOT);
	if (!power_group)
		goto err_free;
	power_group->expanded = true;
	scan_power_group(tree, power_group);
	if (tree->nr_power_nodes > 0) {
		snprintf(power_group->label, sizeof(power_group->label),
			 "USB Charging & Power Supplies (%zu sources)",
			 tree->nr_power_nodes);
		if (node_add_child(root, power_group) != 0)
			goto err_free;
		power_group = NULL;
	} else {
		node_free_recursive(power_group);
		power_group = NULL;
	}

	usb4_group = node_create(USBREP_NODE_GROUP, "usb4", SYSFS_USB4_ROOT);
	if (!usb4_group)
		goto err_free;
	usb4_group->expanded = true;
	scan_usb4_group(tree, usb4_group);
	if (tree->nr_usb4_devices > 0) {
		snprintf(usb4_group->label, sizeof(usb4_group->label),
			 "USB4 / Thunderbolt (%zu domains/routers)",
			 tree->nr_usb4_devices);
		if (node_add_child(root, usb4_group) != 0)
			goto err_free;
		usb4_group = NULL;
	} else {
		node_free_recursive(usb4_group);
		usb4_group = NULL;
	}

	usb_group = node_create(USBREP_NODE_GROUP, "usb", SYSFS_USB_ROOT);
	if (!usb_group)
		goto err_free;
	usb_group->expanded = true;
	scan_usb_bus_group(tree, usb_group);
	snprintf(usb_group->label, sizeof(usb_group->label),
		 "USB Bus Topology (%zu buses, %zu devices)",
		 tree->nr_usb_buses, tree->nr_usb_devices);
	if (node_add_child(root, usb_group) != 0)
		goto err_free;
	usb_group = NULL;

	tree->root = root;
	return 0;

err_free:
	node_free_recursive(typec_group);
	node_free_recursive(power_group);
	node_free_recursive(usb4_group);
	node_free_recursive(usb_group);
	node_free_recursive(root);
	return ret;
}

void usbrep_tree_free(struct usbrep_tree *tree)
{
	if (!tree)
		return;

	node_free_recursive(tree->root);
	memset(tree, 0, sizeof(*tree));
}

time_t usbrep_monotonic_sec(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
		return ts.tv_sec;
	return time(NULL);
}

static void mark_subtree_state(struct usbrep_node *node,
			       enum usbrep_node_state state, time_t now)
{
	size_t i;

	node->state = state;
	node->state_since = now;
	for (i = 0; i < node->nr_children; i++)
		mark_subtree_state(node->children[i], state, now);
}

static void expand_ancestors(struct usbrep_node *node)
{
	struct usbrep_node *p = node->parent;

	while (p) {
		p->expanded = true;
		p = p->parent;
	}
}

static struct usbrep_node *find_child_by_id(struct usbrep_node *parent,
					    const char *id)
{
	size_t i;

	for (i = 0; i < parent->nr_children; i++) {
		if (strcmp(parent->children[i]->id, id) == 0)
			return parent->children[i];
	}
	return NULL;
}

static int merge_children(struct usbrep_node *dst, struct usbrep_node *src,
			  time_t now, size_t *added, size_t *removed)
{
	size_t i;

	/* Mark any existing child absent from src as disconnected */
	for (i = 0; i < dst->nr_children; i++) {
		struct usbrep_node *dc = dst->children[i];

		if (find_child_by_id(src, dc->id))
			continue;

		if (dc->state != USBREP_STATE_DISCONNECTED) {
			mark_subtree_state(dc, USBREP_STATE_DISCONNECTED, now);
			if (removed && dc->type != USBREP_NODE_USB_INTERFACE &&
			    dc->type != USBREP_NODE_TYPEC_ALTMODE)
				(*removed)++;
		}
	}

	/* Update matched children and adopt newly attached ones */
	for (i = 0; i < src->nr_children; i++) {
		struct usbrep_node *sc = src->children[i];
		struct usbrep_node *dc = find_child_by_id(dst, sc->id);

		if (!dc) {
			src->children[i] = NULL;
			mark_subtree_state(sc, USBREP_STATE_NEW, now);
			if (node_add_child(dst, sc) != 0) {
				node_free_recursive(sc);
				return -ENOMEM;
			}
			expand_ancestors(sc);
			if (added && sc->type != USBREP_NODE_USB_INTERFACE &&
			    sc->type != USBREP_NODE_TYPEC_ALTMODE)
				(*added)++;
			continue;
		}

		{
			enum usbrep_node_type old_type = dc->type;
			struct usbrep_power_hist hist;
			bool keep_hist = false;

			if (old_type == USBREP_NODE_TYPEC_PORT &&
			    sc->type == USBREP_NODE_TYPEC_PORT) {
				hist = dc->data.typec_port.hist;
				keep_hist = true;
			} else if (old_type == USBREP_NODE_POWER_SUPPLY &&
				   sc->type == USBREP_NODE_POWER_SUPPLY) {
				hist = dc->data.psy.hist;
				keep_hist = true;
			}

			dc->type = sc->type;
			memcpy(dc->label, sc->label, sizeof(dc->label));
			memcpy(dc->sysfs_path, sc->sysfs_path,
			       sizeof(dc->sysfs_path));
			dc->data = sc->data;
			if (keep_hist &&
			    dc->type == USBREP_NODE_TYPEC_PORT)
				dc->data.typec_port.hist = hist;
			else if (keep_hist)
				dc->data.psy.hist = hist;
		}

		if (dc->state == USBREP_STATE_DISCONNECTED) {
			dc->state = USBREP_STATE_NEW;
			dc->state_since = now;
			expand_ancestors(dc);
			if (added && dc->type != USBREP_NODE_USB_INTERFACE &&
			    dc->type != USBREP_NODE_TYPEC_ALTMODE)
				(*added)++;
		}

		if (merge_children(dc, sc, now, added, removed) != 0)
			return -ENOMEM;
	}

	node_sort_children(dst);
	return 0;
}

int usbrep_tree_merge(struct usbrep_tree *dst, struct usbrep_tree *fresh,
		      time_t now, size_t *added, size_t *removed)
{
	int ret;

	if (added)
		*added = 0;
	if (removed)
		*removed = 0;

	if (!dst || !dst->root || !fresh || !fresh->root)
		return -EINVAL;

	ret = merge_children(dst->root, fresh->root, now, added, removed);
	if (ret != 0)
		return ret;

	dst->nr_typec_ports = fresh->nr_typec_ports;
	dst->nr_cables = fresh->nr_cables;
	dst->nr_usb_buses = fresh->nr_usb_buses;
	dst->nr_usb_devices = fresh->nr_usb_devices;
	dst->nr_usb4_devices = fresh->nr_usb4_devices;
	dst->nr_power_nodes = fresh->nr_power_nodes;
	return 0;
}

static bool expire_node_recursive(struct usbrep_node *node, time_t now)
{
	bool changed = false;
	size_t i;

	if (!node)
		return false;

	if (node->state == USBREP_STATE_NEW &&
	    now - node->state_since >= USBREP_NEW_HIGHLIGHT_S) {
		node->state = USBREP_STATE_NORMAL;
		changed = true;
	}

	for (i = 0; i < node->nr_children; i++) {
		if (expire_node_recursive(node->children[i], now))
			changed = true;
	}

	return changed;
}

bool usbrep_tree_expire_new(struct usbrep_tree *tree, time_t now)
{
	if (!tree || !tree->root)
		return false;

	return expire_node_recursive(tree->root, now);
}

static struct usbrep_node *find_id_recursive(struct usbrep_node *node,
					     const char *id)
{
	size_t i;
	struct usbrep_node *found;

	if (!node || !id)
		return NULL;
	if (strcmp(node->id, id) == 0)
		return node;

	for (i = 0; i < node->nr_children; i++) {
		found = find_id_recursive(node->children[i], id);
		if (found)
			return found;
	}

	return NULL;
}

struct usbrep_node *usbrep_tree_find_id(struct usbrep_tree *tree,
					const char *id)
{
	if (!tree || !tree->root || !id || !id[0])
		return NULL;

	return find_id_recursive(tree->root, id);
}
