/* SPDX-License-Identifier: MIT */
/*
 * devnodes.c - Linux sysfs OS device-node discovery for USB interfaces
 */

#include "devnodes.h"
#include "sysfs_util.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>

static void append_token(char *out, size_t out_len, size_t *used,
			 const char *tok)
{
	int n;

	if (!tok || !tok[0] || *used + 1 >= out_len)
		return;

	n = snprintf(out + *used, out_len - *used, "%s%s",
		     *used > 0 ? ", " : "", tok);
	if (n > 0 && (size_t)n < out_len - *used)
		*used += (size_t)n;
}

static void scan_simple_subdir(const char *base_dir, const char *subname,
			       const char *dev_prefix,
			       char *out, size_t out_len, size_t *used)
{
	char sub[USBREP_PATH_MAX];
	DIR *dir;
	struct dirent *ent;

	if (snprintf(sub, sizeof(sub), "%s/%s",
		     base_dir, subname) >= (int)sizeof(sub))
		return;

	dir = opendir(sub);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char tok[USBREP_STR_MED];

		if (ent->d_name[0] == '.')
			continue;

		snprintf(tok, sizeof(tok), "%s%.80s", dev_prefix, ent->d_name);
		append_token(out, out_len, used, tok);
	}

	closedir(dir);
}

static void scan_net_subdir(const char *iface_dir, char *out,
			    size_t out_len, size_t *used)
{
	char net_dir[USBREP_PATH_MAX];
	DIR *dir;
	struct dirent *ent;

	if (snprintf(net_dir, sizeof(net_dir), "%s/net",
		     iface_dir) >= (int)sizeof(net_dir))
		return;

	dir = opendir(net_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char dev_dir[USBREP_PATH_MAX];
		char state[32];
		char tok[USBREP_STR_MED];

		if (ent->d_name[0] == '.')
			continue;

		if (snprintf(dev_dir, sizeof(dev_dir), "%s/%s",
			     net_dir, ent->d_name) >= (int)sizeof(dev_dir))
			continue;

		sysfs_read_str(dev_dir, "operstate", state, sizeof(state));
		if (state[0])
			snprintf(tok, sizeof(tok), "net:%.48s (%s)",
				 ent->d_name, state);
		else
			snprintf(tok, sizeof(tok), "net:%.48s", ent->d_name);
		append_token(out, out_len, used, tok);
	}

	closedir(dir);
}

static void scan_sound_subdir(const char *iface_dir, char *out,
			      size_t out_len, size_t *used)
{
	char snd_dir[USBREP_PATH_MAX];
	DIR *dir;
	struct dirent *ent;

	if (snprintf(snd_dir, sizeof(snd_dir), "%s/sound",
		     iface_dir) >= (int)sizeof(snd_dir))
		return;

	dir = opendir(snd_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char cdir[USBREP_PATH_MAX];
		char cid[64];
		char tok[USBREP_STR_MED];

		if (strncmp(ent->d_name, "card", 4) != 0)
			continue;
		if (snprintf(cdir, sizeof(cdir), "%s/%s",
			     snd_dir, ent->d_name) >= (int)sizeof(cdir))
			continue;

		if (sysfs_read_str(cdir, "id", cid, sizeof(cid)))
			snprintf(tok, sizeof(tok), "audio:%.48s", cid);
		else
			snprintf(tok, sizeof(tok), "audio:%.48s", ent->d_name);
		append_token(out, out_len, used, tok);
	}

	closedir(dir);
}

static void scan_block_recursive(const char *dir_path, int depth,
				 char *out, size_t out_len, size_t *used)
{
	DIR *dir;
	struct dirent *ent;

	if (depth > 4)
		return;

	dir = opendir(dir_path);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];

		if (ent->d_name[0] == '.')
			continue;
		if (strcmp(ent->d_name, "block") == 0) {
			scan_simple_subdir(dir_path, "block", "/dev/",
					   out, out_len, used);
			continue;
		}
		if (strncmp(ent->d_name, "host", 4) != 0 &&
		    strncmp(ent->d_name, "target", 6) != 0 &&
		    !strchr(ent->d_name, ':'))
			continue;

		if (snprintf(sub, sizeof(sub), "%s/%s",
			     dir_path, ent->d_name) >= (int)sizeof(sub))
			continue;
		if (sysfs_is_dir(sub))
			scan_block_recursive(sub, depth + 1,
					     out, out_len, used);
	}

	closedir(dir);
}

static void scan_input_dir(const char *parent_dir, char *out,
			   size_t out_len, size_t *used)
{
	char inp_dir[USBREP_PATH_MAX];
	DIR *dir;
	struct dirent *ent;

	if (snprintf(inp_dir, sizeof(inp_dir), "%s/input",
		     parent_dir) >= (int)sizeof(inp_dir))
		return;

	dir = opendir(inp_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char idir[USBREP_PATH_MAX];
		DIR *sub;
		struct dirent *sent;

		if (strncmp(ent->d_name, "input", 5) != 0)
			continue;
		if (snprintf(idir, sizeof(idir), "%s/%s",
			     inp_dir, ent->d_name) >= (int)sizeof(idir))
			continue;

		sub = opendir(idir);
		if (!sub)
			continue;
		while ((sent = readdir(sub)) != NULL) {
			char tok[USBREP_STR_MED];

			if (strncmp(sent->d_name, "event", 5) != 0)
				continue;
			snprintf(tok, sizeof(tok), "/dev/input/%.48s",
				 sent->d_name);
			append_token(out, out_len, used, tok);
		}
		closedir(sub);
	}

	closedir(dir);
}

void usbrep_find_iface_devnodes(const char *iface_dir,
				char *out, size_t out_len)
{
	DIR *dir;
	struct dirent *ent;
	size_t used = 0;

	if (!out || out_len == 0)
		return;

	out[0] = '\0';

	scan_simple_subdir(iface_dir, "video4linux", "/dev/",
			   out, out_len, &used);
	scan_simple_subdir(iface_dir, "tty", "/dev/", out, out_len, &used);
	scan_simple_subdir(iface_dir, "bluetooth", "", out, out_len, &used);
	scan_net_subdir(iface_dir, out, out_len, &used);
	scan_sound_subdir(iface_dir, out, out_len, &used);
	scan_input_dir(iface_dir, out, out_len, &used);
	scan_block_recursive(iface_dir, 0, out, out_len, &used);

	/* Inspect direct ttyUSB / HID child directories under interface */
	dir = opendir(iface_dir);
	if (!dir)
		return;

	while ((ent = readdir(dir)) != NULL) {
		char sub[USBREP_PATH_MAX];

		if (strncmp(ent->d_name, "ttyUSB", 6) == 0 ||
		    strncmp(ent->d_name, "ttyACM", 6) == 0) {
			char tok[USBREP_STR_MED];

			snprintf(tok, sizeof(tok), "/dev/%.64s", ent->d_name);
			append_token(out, out_len, &used, tok);
			continue;
		}
		if (strchr(ent->d_name, ':') &&
		    snprintf(sub, sizeof(sub), "%s/%s",
			     iface_dir, ent->d_name) < (int)sizeof(sub) &&
		    sysfs_is_dir(sub)) {
			scan_input_dir(sub, out, out_len, &used);
		}
	}

	closedir(dir);
}
