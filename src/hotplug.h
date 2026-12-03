/* SPDX-License-Identifier: MIT */
/*
 * hotplug.h - Linux kernel uevent monitor for USB and Type-C hotplug events
 */

#ifndef USBREP_HOTPLUG_H
#define USBREP_HOTPLUG_H

#include <stdbool.h>

/**
 * usbrep_hotplug_open - Open a non-blocking kernel uevent netlink socket
 *
 * Listens on NETLINK_KOBJECT_UEVENT (group 1) for real-time USB and Type-C
 * attach, detach, and change notifications from the Linux kernel.
 *
 * Return: File descriptor >= 0 on success, or negative errno on failure.
 */
int usbrep_hotplug_open(void);

/**
 * usbrep_hotplug_drain - Drain queued uevents and check for USB/Type-C changes
 * @fd: Netlink socket file descriptor returned by usbrep_hotplug_open()
 *
 * Reads all currently queued datagrams without blocking.
 *
 * Return: true if at least one USB, Type-C, or USB-PD event was received.
 */
bool usbrep_hotplug_drain(int fd);

/**
 * usbrep_hotplug_close - Close the hotplug netlink socket
 * @fd: File descriptor to close (values < 0 are ignored)
 */
void usbrep_hotplug_close(int fd);

#endif /* USBREP_HOTPLUG_H */
