/* SPDX-License-Identifier: MIT */
/*
 * priv.c - Restrictive on-demand sudo probe for /sys/kernel/debug/usb/
 */

#include "priv.h"

#include <ctype.h>
#include <errno.h>
#include <ncursesw/ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void sanitize_oneline(char *s)
{
	size_t i;

	for (i = 0; s[i] != '\0'; i++) {
		if (s[i] == '\n' || s[i] == '\r' || s[i] == '\t')
			s[i] = ' ';
		else if (!isprint((unsigned char)s[i]))
			s[i] = ' ';
	}
}

static int run_sudo_read_ucsi(char *out, size_t out_len)
{
	int pipefd[2];
	pid_t pid;
	ssize_t total = 0;
	int status = 0;

	if (pipe(pipefd) < 0)
		return -errno;

	pid = fork();
	if (pid < 0) {
		close(pipefd[0]);
		close(pipefd[1]);
		return -errno;
	}

	if (pid == 0) {
		/*
		 * Read-only inspection of UCSI/TCPM debugfs entries via sudo.
		 * Stdin/stderr remain connected to the user's terminal so sudo
		 * can prompt for a password securely.
		 */
		char *argv[] = {
			"sudo",
			"--prompt=[sudo] password for %p (usbrep): ",
			"sh",
			"-c",
			"for d in /sys/kernel/debug/usb/ucsi/* "
			"/sys/kernel/debug/usb/tcpm-*; do "
			"[ -d \"$d\" ] || continue; "
			"printf '%s: ' \"$(basename \"$d\")\"; "
			"for f in \"$d\"/*; do "
			"[ -f \"$f\" ] && [ -r \"$f\" ] || continue; "
			"b=\"$(basename \"$f\")\"; "
			"[ \"$b\" = command ] && continue; "
			"v=\"$(head -c 64 \"$f\" 2>/dev/null | "
			"tr '\\n\\r\\t' '   ')\"; "
			"[ -n \"$v\" ] && printf '%s=%s ' \"$b\" \"$v\"; "
			"done; "
			"done; true",
			NULL,
		};

		close(pipefd[0]);
		if (dup2(pipefd[1], STDOUT_FILENO) < 0)
			_exit(126);
		close(pipefd[1]);

		execvp("sudo", argv);
		_exit(127);
	}

	close(pipefd[1]);
	while (total < (ssize_t)(out_len - 1)) {
		ssize_t n = read(pipefd[0], out + total,
				 out_len - 1 - (size_t)total);

		if (n <= 0)
			break;
		total += n;
	}
	close(pipefd[0]);
	out[total] = '\0';

	if (waitpid(pid, &status, 0) < 0)
		return -errno;
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
		return -EACCES;

	sanitize_oneline(out);
	return 0;
}

static void restore_tui_mode(void)
{
	reset_prog_mode();
	cbreak();
	noecho();
	keypad(stdscr, TRUE);
	nodelay(stdscr, TRUE);
	curs_set(0);
	refresh();
}

int usbrep_priv_probe_typec(struct usbrep_node *node,
			    char *msg, size_t msg_len)
{
	struct usbrep_typec_port_info *p;
	char answer[16];
	char buf[USBREP_STR_LONG];
	int ret;

	if (!node || node->type != USBREP_NODE_TYPEC_PORT) {
		snprintf(msg, msg_len,
			 "Select a USB Type-C port to run a debugfs probe.");
		return 1;
	}

	if (node->state == USBREP_STATE_DISCONNECTED) {
		snprintf(msg, msg_len,
			 "Port is disconnected; skipping privileged probe.");
		return 1;
	}

	p = &node->data.typec_port;
	if (p->voltage_now_uv > 0 && p->signed_current_ua != 0) {
		snprintf(msg, msg_len,
			 "Live V/A/W already available without sudo.");
		return 1;
	}

	/* Temporarily leave ncursesw so confirmation & sudo prompt cleanly */
	def_prog_mode();
	endwin();

	printf("\nusbrep: Normal sysfs did not report full live V/A/W on %s.\n"
	       "Read root-only kernel debugfs (/sys/kernel/debug/usb/ucsi & "
	       "tcpm) via sudo? [y/N]: ", node->id);
	fflush(stdout);

	if (!fgets(answer, sizeof(answer), stdin) ||
	    (answer[0] != 'y' && answer[0] != 'Y')) {
		restore_tui_mode();
		snprintf(msg, msg_len, "Privileged debugfs probe cancelled.");
		return 1;
	}

	buf[0] = '\0';
	ret = run_sudo_read_ucsi(buf, sizeof(buf));
	restore_tui_mode();

	if (ret != 0) {
		snprintf(msg, msg_len,
			 "sudo debugfs probe failed or was denied.");
		return ret;
	}

	if (buf[0]) {
		snprintf(p->debug_note, sizeof(p->debug_note), "%s", buf);
		snprintf(msg, msg_len, "Updated debugfs info for %s.",
			 node->id);
	} else {
		snprintf(p->debug_note, sizeof(p->debug_note),
			 "No extra UCSI/TCPM debugfs metrics exposed.");
		snprintf(msg, msg_len,
			 "Kernel debugfs exposed no additional PD metrics.");
	}

	return 0;
}
