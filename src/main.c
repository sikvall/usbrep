/* SPDX-License-Identifier: MIT */
/*
 * main.c - Entry point for usbrep (Linux USB & Cable Reporter Tool)
 */

#include "config.h"
#include "export.h"
#include "hotplug.h"
#include "ui.h"
#include "usbrep.h"
#include "version.h"

#include <errno.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define WATCH_POLL_MS		1000
#define WATCH_SETTLE_MS		150

static volatile sig_atomic_t watch_stop;

static void watch_on_signal(int sig)
{
	(void)sig;
	watch_stop = 1;
}

static void print_usage(const char *prog)
{
	printf("Usage: %s [OPTIONS]\n"
	       "\n"
	       "Interactive Linux USB and cable reporting tool.\n"
	       "\n"
	       "Options:\n"
	       "  -d, --dump         Print the USB & cable tree and details\n"
	       "  -j, --json         Print the USB & cable report as JSON\n"
	       "  -w, --watch        Keep running and reprint on change\n"
	       "      --device ID    Dump one USB device subtree (e.g. 3-4)\n"
	       "      --port ID      Dump one Type-C port subtree (e.g. port0)\n"
	       "  -e, --export       Write a timestamped text report\n"
	       "      --export-json  Write a timestamped JSON report\n"
	       "  -V, --version      Show version information and exit\n"
	       "  -h, --help         Show this help message and exit\n",
	       prog);
}

static void sleep_ms(long ms)
{
	struct timespec req;

	req.tv_sec = ms / 1000;
	req.tv_nsec = (ms % 1000) * 1000000L;
	nanosleep(&req, NULL);
}

static const struct usbrep_node *resolve_target(struct usbrep_tree *tree,
						const char *device_id,
						const char *port_id,
						const char *prog)
{
	struct usbrep_node *node;

	if (device_id && port_id) {
		fprintf(stderr, "%s: use either --device or --port\n", prog);
		return NULL;
	}
	if (!device_id && !port_id)
		return tree->root;

	node = usbrep_tree_find_id(tree, device_id ? device_id : port_id);
	if (!node) {
		fprintf(stderr, "%s: no node with id '%s'\n", prog,
			device_id ? device_id : port_id);
		return NULL;
	}
	if (port_id && node->type != USBREP_NODE_TYPEC_PORT) {
		fprintf(stderr, "%s: '%s' is not a Type-C port\n",
			prog, port_id);
		return NULL;
	}
	if (device_id &&
	    node->type != USBREP_NODE_USB_DEVICE &&
	    node->type != USBREP_NODE_USB_HUB &&
	    node->type != USBREP_NODE_USB_BUS &&
	    node->type != USBREP_NODE_USB_INTERFACE) {
		fprintf(stderr, "%s: '%s' is not a USB device node\n",
			prog, device_id);
		return NULL;
	}

	return node;
}

static void dump_target(const struct usbrep_tree *tree,
			const struct usbrep_node *node, bool json)
{
	if (node == tree->root) {
		if (json)
			usbrep_tree_dump_json(tree);
		else
			usbrep_tree_dump_text(tree);
		return;
	}

	if (json)
		usbrep_node_dump_json(node);
	else
		usbrep_node_dump_text(node);
}

static int run_watch(struct usbrep_tree *tree, const char *device_id,
		     const char *port_id, bool json, const char *prog)
{
	const struct usbrep_node *target;
	int hotplug_fd;
	time_t last_power_tick;
	bool tty = isatty(STDOUT_FILENO);

	target = resolve_target(tree, device_id, port_id, prog);
	if (!target)
		return 1;

	signal(SIGINT, watch_on_signal);
	signal(SIGTERM, watch_on_signal);

	hotplug_fd = usbrep_hotplug_open();
	last_power_tick = usbrep_monotonic_sec();

	if (json) {
		if (target == tree->root)
			usbrep_tree_dump_json_event(tree, "snapshot", 0, 0);
		else
			usbrep_node_dump_json_event(target, "snapshot", 0, 0);
	} else {
		if (tty)
			fputs("\033[H\033[2J", stdout);
		dump_target(tree, target, false);
		fflush(stdout);
	}

	while (!watch_stop) {
		struct pollfd pfd;
		int pret;
		time_t now;
		size_t added = 0;
		size_t removed = 0;
		bool changed = false;
		const char *reason = NULL;
		const char *keep_id = NULL;
		enum usbrep_node_type keep_type = USBREP_NODE_ROOT;

		if (target != tree->root) {
			keep_id = target->id;
			keep_type = target->type;
		}

		pfd.fd = hotplug_fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pret = poll(hotplug_fd >= 0 ? &pfd : NULL,
			    hotplug_fd >= 0 ? 1 : 0, WATCH_POLL_MS);
		if (pret < 0 && errno != EINTR)
			break;

		if (hotplug_fd >= 0 && (pfd.revents & POLLIN) &&
		    usbrep_hotplug_drain(hotplug_fd)) {
			struct usbrep_tree fresh;

			sleep_ms(WATCH_SETTLE_MS);
			usbrep_hotplug_drain(hotplug_fd);
			if (usbrep_tree_scan(&fresh) == 0) {
				usbrep_tree_merge(tree, &fresh,
						  usbrep_monotonic_sec(),
						  &added, &removed);
				usbrep_tree_free(&fresh);
				changed = true;
				reason = "hotplug";
			}
		}

		now = usbrep_monotonic_sec();
		if (now != last_power_tick) {
			last_power_tick = now;
			if (usbrep_tree_refresh_power(tree) && !changed) {
				changed = true;
				reason = "power";
			}
		}

		if (!changed)
			continue;

		if (keep_id) {
			target = usbrep_tree_find_id(tree, keep_id);
			if (!target || target->type != keep_type) {
				fprintf(stderr,
					"%s: watched node '%s' disappeared\n",
					prog, keep_id);
				usbrep_hotplug_close(hotplug_fd);
				return 1;
			}
		} else {
			target = tree->root;
		}

		if (json) {
			if (target == tree->root)
				usbrep_tree_dump_json_event(tree, reason,
							    added, removed);
			else
				usbrep_node_dump_json_event(target, reason,
							    added, removed);
		} else {
			if (tty)
				fputs("\033[H\033[2J", stdout);
			else
				fputs("\n----\n", stdout);
			dump_target(tree, target, false);
		}
		fflush(stdout);
	}

	usbrep_hotplug_close(hotplug_fd);
	return 0;
}

int main(int argc, char *argv[])
{
	struct usbrep_tree tree;
	bool dump_mode = false;
	bool json_mode = false;
	bool export_mode = false;
	bool export_json = false;
	bool watch_mode = false;
	const char *device_id = NULL;
	const char *port_id = NULL;
	const struct usbrep_node *target;
	int i;
	int ret;

	/* Enable locale-aware UTF-8 wide character rendering in ncursesw */
	setlocale(LC_ALL, "");

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-h") == 0 ||
		    strcmp(argv[i], "--help") == 0) {
			print_usage(argv[0]);
			return 0;
		}
		if (strcmp(argv[i], "-V") == 0 ||
		    strcmp(argv[i], "--version") == 0) {
			printf("%s %s (built %s)\n"
			       "Author:  %s\n"
			       "License: %s\n",
			       USBREP_NAME, USBREP_VERSION, USBREP_BUILD_DATE,
			       USBREP_AUTHOR, USBREP_LICENSE);
			return 0;
		}
		if (strcmp(argv[i], "-d") == 0 ||
		    strcmp(argv[i], "--dump") == 0) {
			dump_mode = true;
			continue;
		}
		if (strcmp(argv[i], "-j") == 0 ||
		    strcmp(argv[i], "--json") == 0) {
			json_mode = true;
			continue;
		}
		if (strcmp(argv[i], "-w") == 0 ||
		    strcmp(argv[i], "--watch") == 0) {
			watch_mode = true;
			continue;
		}
		if (strcmp(argv[i], "--device") == 0) {
			if (i + 1 >= argc) {
				fprintf(stderr, "%s: --device requires an id\n",
					argv[0]);
				return 1;
			}
			device_id = argv[++i];
			continue;
		}
		if (strcmp(argv[i], "--port") == 0) {
			if (i + 1 >= argc) {
				fprintf(stderr, "%s: --port requires an id\n",
					argv[0]);
				return 1;
			}
			port_id = argv[++i];
			continue;
		}
		if (strcmp(argv[i], "-e") == 0 ||
		    strcmp(argv[i], "--export") == 0) {
			export_mode = true;
			continue;
		}
		if (strcmp(argv[i], "--export-json") == 0) {
			export_mode = true;
			export_json = true;
			continue;
		}

		fprintf(stderr, "%s: unrecognized option '%s'\n",
			argv[0], argv[i]);
		fprintf(stderr, "Try '%s --help' for more information.\n",
			argv[0]);
		return 1;
	}

	if (device_id || port_id)
		dump_mode = dump_mode || !json_mode;

	ret = usbrep_tree_scan(&tree);
	if (ret != 0) {
		fprintf(stderr, "%s: failed to scan USB topology (%d)\n",
			argv[0], ret);
		return 1;
	}

	if (watch_mode) {
		ret = run_watch(&tree, device_id, port_id, json_mode, argv[0]);
	} else if (export_mode) {
		char path[USBREP_STR_MED];

		ret = usbrep_export_report(&tree, export_json || json_mode,
					   path, sizeof(path));
		if (ret == 0)
			printf("%s\n", path);
		else
			fprintf(stderr, "%s: failed to export report (%d)\n",
				argv[0], ret);
	} else if (json_mode || dump_mode) {
		target = resolve_target(&tree, device_id, port_id, argv[0]);
		if (!target) {
			ret = 1;
		} else {
			dump_target(&tree, target, json_mode);
			ret = 0;
		}
	} else {
		ret = usbrep_ui_run(&tree);
		if (ret != 0) {
			fprintf(stderr,
				"%s: failed to initialize ncursesw UI (%d)\n",
				argv[0], ret);
		}
	}

	usbrep_tree_free(&tree);
	return ret == 0 ? 0 : 1;
}
