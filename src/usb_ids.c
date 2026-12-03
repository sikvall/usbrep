/* SPDX-License-Identifier: MIT */
/*
 * usb_ids.c - Lightweight reader for the Linux usb.ids database
 *
 * Scans the system usb.ids file on demand for a given VID/PID pair. Because
 * a typical system has only a handful of attached USB devices, scanning
 * takes a few milliseconds total while keeping memory overhead near zero.
 */

#include "usb_ids.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static const char *const usb_ids_paths[] = {
	"/usr/share/hwdata/usb.ids",
	"/usr/share/misc/usb.ids",
	"/usr/share/usb.ids",
	NULL,
};

static FILE *open_usb_ids(void)
{
	FILE *fp;
	int i;

	for (i = 0; usb_ids_paths[i] != NULL; i++) {
		fp = fopen(usb_ids_paths[i], "r");
		if (fp)
			return fp;
	}

	return NULL;
}

static void trim_trailing(char *s)
{
	size_t n = strlen(s);

	while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
			 s[n - 1] == ' '  || s[n - 1] == '\t')) {
		s[--n] = '\0';
	}
}

static bool parse_hex16(const char *s, uint16_t *out)
{
	unsigned int val = 0;
	int i;

	for (i = 0; i < 4; i++) {
		unsigned char c = (unsigned char)s[i];

		if (!isxdigit(c))
			return false;
		val <<= 4;
		if (c >= '0' && c <= '9')
			val |= (unsigned int)(c - '0');
		else if (c >= 'a' && c <= 'f')
			val |= (unsigned int)(c - 'a' + 10);
		else
			val |= (unsigned int)(c - 'A' + 10);
	}

	*out = (uint16_t)val;
	return true;
}

void usb_ids_lookup(uint16_t vid, uint16_t pid,
		    char *vendor, size_t vlen,
		    char *product, size_t plen)
{
	FILE *fp;
	char line[512];
	bool in_vendor = false;

	if (vendor && vlen > 0)
		vendor[0] = '\0';
	if (product && plen > 0)
		product[0] = '\0';

	fp = open_usb_ids();
	if (!fp)
		return;

	while (fgets(line, sizeof(line), fp)) {
		uint16_t id;

		if (line[0] == '#' || line[0] == '\n' || line[0] == '\r')
			continue;

		/* Section markers (e.g. "C 00") terminate the vendor list */
		if (line[0] == 'C' && line[1] == ' ')
			break;

		/* Top-level vendor entry: "VVVV  Vendor Name" */
		if (line[0] != '\t') {
			if (in_vendor)
				break;
			if (!parse_hex16(line, &id) || id != vid)
				continue;

			in_vendor = true;
			if (vendor && vlen > 0 && strlen(line) > 6) {
				const char *name = line + 4;

				while (*name == ' ' || *name == '\t')
					name++;
				snprintf(vendor, vlen, "%s", name);
				trim_trailing(vendor);
			}
			continue;
		}

		/* Product entry under matched vendor: "\tPPPP  Product Name" */
		if (in_vendor && line[0] == '\t' && line[1] != '\t') {
			if (!parse_hex16(line + 1, &id) || id != pid)
				continue;

			if (product && plen > 0 && strlen(line) > 7) {
				const char *name = line + 5;

				while (*name == ' ' || *name == '\t')
					name++;
				snprintf(product, plen, "%s", name);
				trim_trailing(product);
			}
			break;
		}
	}

	fclose(fp);
}
