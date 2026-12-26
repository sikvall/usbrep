/* SPDX-License-Identifier: MIT */
/*
 * export.h - Plain-text and JSON USB & cable report exporters
 */

#ifndef USBREP_EXPORT_H
#define USBREP_EXPORT_H

#include "usbrep.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/**
 * usbrep_write_node_details - Write compact per-node facts to a text stream
 * @fp:     Destination stream
 * @node:   Topology node
 * @indent: Leading space count for detail lines
 */
void usbrep_write_node_details(FILE *fp, const struct usbrep_node *node,
			       int indent);

/**
 * usbrep_tree_dump_text - Print the topology tree and node details to stdout
 * @tree: Scanned topology tree
 */
void usbrep_tree_dump_text(const struct usbrep_tree *tree);

/**
 * usbrep_tree_dump_json - Print the topology tree as JSON to stdout
 * @tree: Scanned topology tree
 */
void usbrep_tree_dump_json(const struct usbrep_tree *tree);

/**
 * usbrep_node_dump_text - Print one topology subtree and its details
 * @node: Root of the subtree to print
 */
void usbrep_node_dump_text(const struct usbrep_node *node);

/**
 * usbrep_node_dump_json - Print one topology subtree as JSON
 * @node: Root of the subtree to print
 */
void usbrep_node_dump_json(const struct usbrep_node *node);

/**
 * usbrep_tree_dump_json_event - Print one NDJSON watch event for the full tree
 * @tree:    Scanned topology tree
 * @event:   Event name such as "snapshot", "hotplug", or "power"
 * @added:   Nodes attached since the previous event
 * @removed: Nodes unplugged since the previous event
 */
void usbrep_tree_dump_json_event(const struct usbrep_tree *tree,
				 const char *event, size_t added,
				 size_t removed);

/**
 * usbrep_node_dump_json_event - Print one NDJSON watch event for a subtree
 * @node:    Root of the subtree to print
 * @event:   Event name such as "snapshot", "hotplug", or "power"
 * @added:   Nodes attached since the previous event
 * @removed: Nodes unplugged since the previous event
 */
void usbrep_node_dump_json_event(const struct usbrep_node *node,
				 const char *event, size_t added,
				 size_t removed);

/**
 * usbrep_export_report - Write a comprehensive USB & cable report to a file
 * @tree:     Scanned topology tree to export
 * @json:     True to write JSON, false to write plain text
 * @out_path: Output buffer receiving the generated filename
 * @path_len: Size of @out_path in bytes
 *
 * Writes a timestamped report (usbrep-report-YYYYMMDD-HHMMSS.txt or .json)
 * in the current working directory.
 *
 * Return: 0 on success, negative errno on I/O failure.
 */
int usbrep_export_report(const struct usbrep_tree *tree, bool json,
			 char *out_path, size_t path_len);

#endif /* USBREP_EXPORT_H */
