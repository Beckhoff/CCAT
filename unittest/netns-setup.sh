#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG

usage() {
	cat >&2 << EOF
USAGE: ${0##*/} <n> <interface>
	Move <interface> into the network namespace ns<n>, give it
	192.168.1.<n>/24 and wait up to 10s for its carrier. The namespace is
	created if needed, netns-teardown.sh deletes it.
EOF
	exit 1
}

set -e
set -u

readonly n="${1?Missing <n>$(usage)}"
readonly interface="${2?Missing <interface>$(usage)}"
readonly ns="ns${n}"

test -e "/run/netns/${ns}" || ip netns add "${ns}"
ip link set "${interface}" netns "${ns}"
# Only the traffic of the test, no IPv6 neighbour or router solicitations.
ip netns exec "${ns}" sysctl -q -w "net.ipv6.conf.${interface}.disable_ipv6=1" || true
ip -n "${ns}" addr add "192.168.1.${n}/24" dev "${interface}"
ip -n "${ns}" link set "${interface}" up

retries=100
until test "$(ip netns exec "${ns}" cat "/sys/class/net/${interface}/carrier" 2> /dev/null)" = 1; do
	retries=$((retries - 1))
	if test "${retries}" -eq 0; then
		printf 'no link on %s\n' "${interface}" >&2
		exit 1
	fi
	# The link takes a few seconds to come up, poll it every 100ms.
	sleep 0.1
done
