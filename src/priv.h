/* SPDX-License-Identifier: MIT */
/*
 * priv.h - Restrictive on-demand sudo probe for root-only USB debugfs data
 *
 * usbrep runs as a normal user for all standard sysfs data. This helper is
 * only invoked when normal sysfs lacks live telemetry and the user explicitly
 * requests a privileged debugfs read (e.g. UCSI/TCPM debugfs).
 */

#ifndef USBREP_PRIV_H
#define USBREP_PRIV_H

#include "usbrep.h"

/**
 * usbrep_priv_probe_typec - Interactively probe root-only UCSI/TCPM debugfs
 * @node:      Selected USBREP_NODE_TYPEC_PORT node to enrich
 * @msg:       Output status message buffer for the TUI footer
 * @msg_len:   Size of @msg in bytes
 *
 * Refuses to elevate if live voltage/current telemetry is already available
 * without root. Otherwise suspends ncursesw, asks for user confirmation,
 * invokes sudo to read read-only debugfs state, stores a concise summary in
 * node->data.typec_port.debug_note, and restores ncursesw.
 *
 * Return: 0 on success, >0 if skipped/cancelled, negative errno on error.
 */
int usbrep_priv_probe_typec(struct usbrep_node *node,
			    char *msg, size_t msg_len);

#endif /* USBREP_PRIV_H */
