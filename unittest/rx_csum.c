// SPDX-License-Identifier: MIT
/*
 * Check that the stack verifies the checksums of frames a netdev receives.
 *
 * usage: rx_csum <tx netns> <tx interface> <tx ip> <rx netns> <rx ip>
 *
 * Sends UDP datagrams to port 7777 of <rx ip> as raw frames on <tx
 * interface>, to the MAC address of the interface that owns <rx ip>: a good
 * one, some with a wrong UDP checksum and a good one again. A UDP socket in
 * <rx netns> has to receive both good datagrams and none of the bad ones.
 * The FCS and the IP header checksum of every frame are right, so only the
 * stack's UDP checksum verification can drop the bad ones.
 *
 * A netns is a name in /run/netns, or "-" for the current one.
 *
 * Copyright (C) Beckhoff Automation GmbH & Co. KG
 */

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "util.h"

#define PORT 7777
#define BAD_FRAMES 5
#define TIMEOUT_MS 1000

struct frame {
	struct ether_header eth;
	struct iphdr ip;
	struct udphdr udp;
	char payload[32];
} __attribute__((packed));

static uint32_t sum16(const void *data, size_t len, uint32_t sum)
{
	const uint8_t *p = data;

	for (; len > 1; len -= 2, p += 2)
		sum += (uint32_t)p[0] << 8 | p[1];
	if (len)
		sum += (uint32_t)p[0] << 8;
	return sum;
}

static uint16_t fold(uint32_t sum)
{
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	return htons((uint16_t)~sum);
}

static void build(struct frame *f, const unsigned char *src_mac,
		  const unsigned char *dst_mac, in_addr_t src, in_addr_t dst,
		  const char *payload, int bad)
{
	struct {
		in_addr_t src, dst;
		uint8_t zero, proto;
		uint16_t len;
	} __attribute__((packed)) pseudo;

	memset(f, 0, sizeof(*f));
	memcpy(f->eth.ether_dhost, dst_mac, ETH_ALEN);
	memcpy(f->eth.ether_shost, src_mac, ETH_ALEN);
	f->eth.ether_type = htons(ETHERTYPE_IP);
	f->ip.version = 4;
	f->ip.ihl = 5;
	f->ip.ttl = 64;
	f->ip.protocol = IPPROTO_UDP;
	f->ip.tot_len = htons(sizeof(*f) - sizeof(f->eth));
	f->ip.saddr = src;
	f->ip.daddr = dst;
	f->ip.check = fold(sum16(&f->ip, sizeof(f->ip), 0));
	f->udp.source = htons(PORT);
	f->udp.dest = htons(PORT);
	f->udp.len = htons(sizeof(f->udp) + sizeof(f->payload));
	snprintf(f->payload, sizeof(f->payload), "%s", payload);

	pseudo.src = src;
	pseudo.dst = dst;
	pseudo.zero = 0;
	pseudo.proto = IPPROTO_UDP;
	pseudo.len = f->udp.len;
	f->udp.check = fold(sum16(&f->udp, sizeof(f->udp) + sizeof(f->payload),
				  sum16(&pseudo, sizeof(pseudo), 0)));
	/* a wrong, but not the "no checksum" value 0 */
	if (bad)
		f->udp.check ^= htons(0x0101);
}

/* Return 1 if a datagram with <payload> arrives within TIMEOUT_MS. */
static int receive(int fd, const char *payload)
{
	struct pollfd pfd = { .fd = fd, .events = POLLIN };
	char buf[64];

	while (poll(&pfd, 1, TIMEOUT_MS) > 0) {
		ssize_t len = recv(fd, buf, sizeof(buf) - 1, 0);

		if (len < 0)
			die("recv");
		buf[len] = '\0';
		if (!strcmp(buf, payload))
			return 1;
		printf("received unexpected datagram \"%s\"\n", buf);
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct sockaddr_in local = { .sin_family = AF_INET,
				     .sin_port = htons(PORT) };
	struct sockaddr_ll ll = { .sll_family = AF_PACKET };
	unsigned char tx_mac[ETH_ALEN], rx_mac[ETH_ALEN];
	struct ifreq ifr = { 0 };
	struct frame f;
	int tx, rx, i, failures = 0;
	in_addr_t tx_ip, rx_ip;
	char payload[32];

	if (argc != 6) {
		fprintf(stderr,
			"usage: %s <tx netns> <tx interface> <tx ip> <rx netns> <rx ip>\n",
			argv[0]);
		return 2;
	}
	tx_ip = inet_addr(argv[3]);
	rx_ip = inet_addr(argv[5]);

	/* UDP socket and the MAC address of the receiving interface */
	enter_netns(argv[4]);
	rx = socket(AF_INET, SOCK_DGRAM, 0);
	if (rx < 0)
		die("socket");
	local.sin_addr.s_addr = rx_ip;
	if (bind(rx, (struct sockaddr *)&local, sizeof(local)))
		die("bind");
	{
		struct if_nameindex *ifs = if_nameindex(), *it;
		int found = 0;

		if (!ifs)
			die("if_nameindex");
		for (it = ifs; it->if_index && !found; it++) {
			struct ifreq q = { 0 };

			snprintf(q.ifr_name, sizeof(q.ifr_name), "%s", it->if_name);
			if (ioctl(rx, SIOCGIFADDR, &q) ||
			    ((struct sockaddr_in *)&q.ifr_addr)->sin_addr.s_addr != rx_ip)
				continue;
			if (ioctl(rx, SIOCGIFHWADDR, &q))
				die("SIOCGIFHWADDR");
			memcpy(rx_mac, q.ifr_hwaddr.sa_data, ETH_ALEN);
			found = 1;
		}
		if_freenameindex(ifs);
		if (!found) {
			fprintf(stderr, "no interface with %s in %s\n", argv[5], argv[4]);
			return 2;
		}
	}

	/* raw socket on the sending interface */
	enter_netns(argv[1]);
	tx = socket(AF_PACKET, SOCK_RAW, 0);
	if (tx < 0)
		die("socket");
	snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", argv[2]);
	if (ioctl(tx, SIOCGIFHWADDR, &ifr))
		die("SIOCGIFHWADDR");
	memcpy(tx_mac, ifr.ifr_hwaddr.sa_data, ETH_ALEN);
	ll.sll_ifindex = if_nametoindex(argv[2]);
	if (!ll.sll_ifindex)
		die(argv[2]);
	if (bind(tx, (struct sockaddr *)&ll, sizeof(ll)))
		die("bind");

	for (i = 0; i < BAD_FRAMES + 2; i++) {
		const int bad = i > 0 && i <= BAD_FRAMES;
		int received;

		snprintf(payload, sizeof(payload), "%s %d", bad ? "bad" : "good", i);
		build(&f, tx_mac, rx_mac, tx_ip, rx_ip, payload, bad);
		if (send(tx, &f, sizeof(f), 0) != (ssize_t)sizeof(f))
			die("send");
		received = receive(rx, payload);
		if (received == bad) {
			printf("FAIL %s checksum: %s\n", bad ? "wrong" : "right",
			       bad ? "received" : "not received");
			failures++;
		} else {
			printf("PASS %s checksum: %s\n", bad ? "wrong" : "right",
			       bad ? "dropped" : "received");
		}
	}
	return failures ? 1 : 0;
}
