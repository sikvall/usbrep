/* SPDX-License-Identifier: MIT */
/*
 * main.c - Entry point for usbrep (Linux USB & Cable Reporter Tool)
 */

#include "config.h"
#include "ui.h"
#include "usbrep.h"
#include "version.h"

#include <locale.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void print_usage(const char *prog)
{
	printf("Usage: %s [OPTIONS]\n"
	       "\n"
	       "Interactive Linux USB and cable reporting tool.\n"
	       "\n"
	       "Options:\n"
	       "  -d, --dump      Print the USB & cable tree to stdout\n"
	       "  -V, --version   Show version information and exit\n"
	       "  -h, --help      Show this help message and exit\n",
	       prog);
}

int main(int argc, char *argv[])
{
	struct usbrep_tree tree;
	bool dump_mode = false;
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

		fprintf(stderr, "%s: unrecognized option '%s'\n",
			argv[0], argv[i]);
		fprintf(stderr, "Try '%s --help' for more information.\n",
			argv[0]);
		return 1;
	}

	ret = usbrep_tree_scan(&tree);
	if (ret != 0) {
		fprintf(stderr, "%s: failed to scan USB topology (%d)\n",
			argv[0], ret);
		return 1;
	}

	if (dump_mode) {
		usbrep_tree_dump(&tree);
		ret = 0;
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
