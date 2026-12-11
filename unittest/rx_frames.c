// SPDX-License-Identifier: MIT
/*
 * Send frames with random contents on one interface and check that another
 * interface receives each of them with the same length and contents.
 *
 * usage: rx_frames <tx netns> <tx interface> <rx netns> <rx interface>
 *
 * A netns is a name in /run/netns, or "-" for the current one. The frames
 * use the local experimental EtherType 0x88b5, so other traffic on the
 * receiving interface is ignored. Frames shorter than 60 bytes are padded on
 * the wire, so for them the padded length is accepted, too.
 *
 * Copyright (C) Beckhoff Automation GmbH & Co. KG
 */

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <poll.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define ETH_P_TEST 0x88b5
#define FRAMES_PER_SIZE 5
#define TIMEOUT_MS 1000

struct test_hdr {
	struct ether_header eth;
	char magic[4];
	uint32_t run;
	uint32_t seq;
} __attribute__((packed));

static const size_t sizes[] = {
	sizeof(struct test_hdr), 42, 59, 60, 61, 64, 100, 128, 256, 512,
	1000, 1499, 1500, 1513, 1514,
};

struct port {
	int fd;
	int ifindex;
	unsigned char mac[ETH_ALEN];
};

static void die(const char *what)
{
	perror(what);
	exit(2);
}

static void enter_netns(const char *name)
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

/* Open a packet socket on <interface> in <netns>, receiving only <proto>. */
static void open_port(struct port *port, const char *netns,
		      const char *interface, uint16_t proto)
{
	struct sockaddr_ll addr = { .sll_family = AF_PACKET };
	struct ifreq ifr = { 0 };

	enter_netns(netns);
	port->fd = socket(AF_PACKET, SOCK_RAW, htons(proto));
	if (port->fd < 0)
		die("socket");
	port->ifindex = if_nametoindex(interface);
	if (!port->ifindex)
		die(interface);
	snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", interface);
	if (ioctl(port->fd, SIOCGIFHWADDR, &ifr))
		die("SIOCGIFHWADDR");
	memcpy(port->mac, ifr.ifr_hwaddr.sa_data, ETH_ALEN);
	addr.sll_protocol = htons(proto);
	addr.sll_ifindex = port->ifindex;
	if (bind(port->fd, (struct sockaddr *)&addr, sizeof(addr)))
		die("bind");
}

/* getrandom() may return less than asked for above 256 bytes */
static void fill_random(void *buf, size_t len)
{
	unsigned char *p = buf;

	while (len) {
		const ssize_t n = getrandom(p, len, 0);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			die("getrandom");
		}
		p += n;
		len -= (size_t)n;
	}
}

static void build_frame(unsigned char *frame, size_t size, uint32_t run,
			uint32_t seq, const struct port *tx,
			const struct port *rx)
{
	struct test_hdr *hdr = (struct test_hdr *)frame;

	memcpy(hdr->eth.ether_dhost, rx->mac, ETH_ALEN);
	memcpy(hdr->eth.ether_shost, tx->mac, ETH_ALEN);
	hdr->eth.ether_type = htons(ETH_P_TEST);
	memcpy(hdr->magic, "CCAT", sizeof(hdr->magic));
	hdr->run = htonl(run);
	hdr->seq = htonl(seq);
	fill_random(frame + sizeof(*hdr), size - sizeof(*hdr));
}

static long elapsed_ms(const struct timespec *start)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (now.tv_sec - start->tv_sec) * 1000 +
	       (now.tv_nsec - start->tv_nsec) / 1000000;
}

/*
 * Wait for frame <seq> and return its length, or -1 on timeout. Frames of
 * other tests or older sequence numbers are skipped.
 */
static ssize_t receive_frame(const struct port *rx, unsigned char *buf,
			     size_t buf_size, uint32_t run, uint32_t seq)
{
	struct pollfd pfd = { .fd = rx->fd, .events = POLLIN };
	const struct test_hdr *hdr = (const struct test_hdr *)buf;
	struct timespec start;
	long left;

	clock_gettime(CLOCK_MONOTONIC, &start);
	while ((left = TIMEOUT_MS - elapsed_ms(&start)) > 0) {
		ssize_t len;

		if (poll(&pfd, 1, (int)left) <= 0)
			continue;
		/* MSG_TRUNC returns the real length of longer frames */
		len = recv(rx->fd, buf, buf_size, MSG_TRUNC);
		if (len < (ssize_t)sizeof(*hdr))
			continue;
		if (memcmp(hdr->magic, "CCAT", sizeof(hdr->magic)) ||
		    ntohl(hdr->run) != run || ntohl(hdr->seq) != seq)
			continue;
		return len;
	}
	return -1;
}

int main(int argc, char **argv)
{
	unsigned char sent[ETH_FRAME_LEN], received[ETH_FRAME_LEN + 64];
	struct port tx, rx;
	uint32_t run, seq = 0;
	int failures = 0;
	size_t s;

	if (argc != 5) {
		fprintf(stderr,
			"usage: %s <tx netns> <tx interface> <rx netns> <rx interface>\n",
			argv[0]);
		return 2;
	}
	/* frames of the tx port are sent only, receive nothing there */
	open_port(&tx, argv[1], argv[2], 0);
	open_port(&rx, argv[3], argv[4], ETH_P_TEST);
	/* tells the frames of this run from those of an earlier one */
	fill_random(&run, sizeof(run));

	for (s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
		const size_t size = sizes[s];
		const size_t padded = size < ETH_ZLEN ? ETH_ZLEN : size;
		const char *error = NULL;
		ssize_t len = 0;
		int i;

		for (i = 0; i < FRAMES_PER_SIZE && !error; i++, seq++) {
			build_frame(sent, size, run, seq, &tx, &rx);
			if (send(tx.fd, sent, size, 0) != (ssize_t)size)
				die("send");
			len = receive_frame(&rx, received, sizeof(received),
					    run, seq);
			if (len < 0)
				error = "not received";
			else if ((size_t)len != size && (size_t)len != padded)
				error = "wrong length";
			else if (memcmp(sent, received, size))
				error = "wrong contents";
		}
		if (error) {
			printf("FAIL frame %zu: %s (received %zd bytes, expected %zu)\n",
			       size, error, len, padded);
			failures++;
		} else {
			printf("PASS frame %zu: received %zd bytes\n", size,
			       len);
		}
	}
	return failures ? 1 : 0;
}
