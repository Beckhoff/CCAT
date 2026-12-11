#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG

usage() {
	cat >&2 << EOF
USAGE: ${0##*/} [<interface>...]
	Delete the network namespaces of netns-setup.sh and wait up to 10s for
	every <interface> to come back.
EOF
	exit 1
}

set -e
set -u

case "${1-}" in
	-*) usage ;;
esac

ip netns del ns1 2> /dev/null || true
ip netns del ns2 2> /dev/null || true

for interface in "$@"; do
	retries=100
	until ip link show dev "${interface}" > /dev/null 2>&1; do
		retries=$((retries - 1))
		if test "${retries}" -eq 0; then
			printf '%s did not come back from its namespace\n' "${interface}" >&2
			exit 1
		fi
		# The kernel moves the interfaces back asynchronously, poll every 100ms.
		sleep 0.1
	done
done
