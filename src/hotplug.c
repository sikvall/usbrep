/* SPDX-License-Identifier: MIT */
/*
 * hotplug.c - Linux NETLINK_KOBJECT_UEVENT listener for USB & Type-C events
 *
 * Subscribes directly to kernel kobject uevents without requiring libudev.
 * When a USB device, hub, Type-C cable, or PD partner is attached or removed,
 * the socket becomes readable so the UI poll() loop can react immediately.
 */

#include "hotplug.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define UEVENT_BUF_SIZE		4096

static bool uevent_is_usb_related(const char *buf, ssize_t len)
{
	ssize_t pos = 0;

	while (pos < len) {
		const char *kv = buf + pos;
		size_t kv_len = strnlen(kv, (size_t)(len - pos));

		if (strcmp(kv, "SUBSYSTEM=usb") == 0 ||
		    strcmp(kv, "SUBSYSTEM=typec") == 0 ||
		    strcmp(kv, "SUBSYSTEM=usb_power_delivery") == 0 ||
		    strcmp(kv, "SUBSYSTEM=power_supply") == 0 ||
		    strcmp(kv, "SUBSYSTEM=extcon") == 0 ||
		    strcmp(kv, "SUBSYSTEM=thunderbolt") == 0)
			return true;

		pos += (ssize_t)kv_len + 1;
	}

	return false;
}

int usbrep_hotplug_open(void)
{
	struct sockaddr_nl addr;
	int fd;
	int flags;
	int ret;

	fd = socket(AF_NETLINK, SOCK_DGRAM, NETLINK_KOBJECT_UEVENT);
	if (fd < 0)
		return -errno;

	flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
		ret = -errno;
		goto err_close;
	}

	memset(&addr, 0, sizeof(addr));
	addr.nl_family = AF_NETLINK;
	addr.nl_pid = 0;
	addr.nl_groups = 1; /* Kernel uevent multicast group */

	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		ret = -errno;
		goto err_close;
	}

	return fd;

err_close:
	close(fd);
	return ret;
}

bool usbrep_hotplug_drain(int fd)
{
	char buf[UEVENT_BUF_SIZE];
	bool relevant = false;

	if (fd < 0)
		return false;

	for (;;) {
		ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);

		if (n < 0) {
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				break;
			break;
		}
		if (n == 0)
			break;

		buf[n] = '\0';
		if (uevent_is_usb_related(buf, n))
			relevant = true;
	}

	return relevant;
}

void usbrep_hotplug_close(int fd)
{
	if (fd >= 0)
		close(fd);
}
