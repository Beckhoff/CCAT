/* SPDX-License-Identifier: MIT */
/*
 * Helpers for the C tests.
 *
 * Copyright (C) Beckhoff Automation GmbH & Co. KG
 */

#ifndef CCAT_UNITTEST_UTIL_H
#define CCAT_UNITTEST_UTIL_H

#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Print <what> with the error of the last call and exit with 2. */
static inline __attribute__((noreturn)) void die(const char *what)
{
	perror(what);
	exit(2);
}

/*
 * Move the calling thread into the netns <name> in /run/netns, or stay in
 * the current one for "-". Sockets keep the netns they were created in, so
 * a test can open one socket, enter the next netns and open the next.
 */
static inline void enter_netns(const char *name)
{
	char path[256];
	int fd;

	if (!strcmp(name, "-"))
		return;
	snprintf(path, sizeof(path), "/run/netns/%s", name);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		die(path);
	if (setns(fd, CLONE_NEWNET))
		die("setns");
	close(fd);
}

#endif
