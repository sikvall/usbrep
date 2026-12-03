/* SPDX-License-Identifier: MIT */
/*
 * export.h - Plain-text system USB & cable report exporter
 */

#ifndef USBREP_EXPORT_H
#define USBREP_EXPORT_H

#include "usbrep.h"

#include <stddef.h>

/**
 * usbrep_export_report - Write a comprehensive USB & cable report to a file
 * @tree:     Scanned topology tree to export
 * @out_path: Output buffer receiving the generated filename
 * @path_len: Size of @out_path in bytes
 *
 * Writes a timestamped report (usbrep-report-YYYYMMDD-HHMMSS.txt) in the
 * current working directory containing the full topology tree and node specs.
 *
 * Return: 0 on success, negative errno on I/O failure.
 */
int usbrep_export_report(const struct usbrep_tree *tree,
			 char *out_path, size_t path_len);

#endif /* USBREP_EXPORT_H */
