#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG

usage() {
	cat >&2 << EOF
USAGE: ${0##*/} <n> <peer>
	Wait up to 5s until 192.168.1.<peer> answers a ping from the network
	namespace ns<n> of netns-setup.sh.

	A carrier doesn't mean that frames get through yet: the switch of the
	test rack drops every frame for up to 100ms after a link comes up.
EOF
	exit 1
}

set -e
set -u

readonly n="${1?Missing <n>$(usage)}"
readonly peer="${2?Missing <peer>$(usage)}"

if ! out="$(ip netns exec "ns${n}" ping -c 1 -w 5 -i 0.01 "192.168.1.${peer}")"; then
	printf 'no answer from 192.168.1.%s in ns%s\n' "${peer}" "${n}" >&2
	exit 1
fi
# Show when the path wasn't ready right away.
printf '%s\n' "${out}" | grep 'packets transmitted' | grep -v '^1 packets transmitted' || true
