#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG

usage() {
	cat >&2 << EOF
USAGE: ${0##*/} <command>
	Check that the ccat netdev still receives after the CCAT FIFOs were
	reset. ccat_netdev resets them and refills the RX descriptors on every
	probe and every link up. The ccat netdev goes to ns1 (192.168.1.1),
	<rte0> to ns2 (192.168.1.2). A round passes if the ccat netdev receives
	a ping reply.

COMMANDS:
	setup <rte0>
	reload <count>
		reload ccat_netdev <count> times and check every round
	check <round>
		check once, <round> names it in the output
	teardown
EOF
	exit 1
}

ccat_netdev_name() {
	dmesg | sed -n 's/.*ccat_netdev: registered \([^ ]*\) as network device.*/\1/p' | tail -n 1
}

# The interface is checked by check_rx, don't stop on a missing carrier.
move_ccat_to_ns1() {
	local _interface

	_interface="$(ccat_netdev_name)"
	printf '%s\n' "${_interface}" > "${state}"
	"${script_path}/netns-setup.sh" 1 "${_interface}" || true
}

# Returns 0 if the ccat netdev receives the reply of rte0.
check_rx() {
	local _round="${1}"
	local _interface

	_interface="$(cat "${state}")"
	if ip netns exec ns1 ping -q -c 1 -w 5 192.168.1.2 > /dev/null; then
		printf 'PASS %s\n' "${_round}"
		return 0
	fi
	printf 'FAIL %s: %s receives nothing\n' "${_round}" "${_interface}"
	ip -n ns1 -statistics link show dev "${_interface}" || true
	return 1
}

set -e
set -u

readonly state=/run/ccat-fifo-reset.interface
readonly peer_state=/run/ccat-fifo-reset.peer
script_path="$(cd "$(dirname "${0}")" && pwd)"
readonly script_path

case "${1-}" in
	setup)
		readonly rte0="${2?Missing <rte0>$(usage)}"
		printf '%s\n' "${rte0}" > "${peer_state}"
		"${script_path}/netns-setup.sh" 2 "${rte0}"
		move_ccat_to_ns1
		;;
	reload)
		readonly count="${2?Missing <count>$(usage)}"
		failures=0
		i=1
		while test "${i}" -le "${count}"; do
			rmmod ccat_netdev
			modprobe ccat_netdev
			move_ccat_to_ns1
			check_rx "reload ${i}" || failures=$((failures + 1))
			i=$((i + 1))
		done
		printf 'Result: %s of %s reloads without RX\n' "${failures}" "${count}"
		test "${failures}" -eq 0
		;;
	check)
		check_rx "${2?Missing <round>$(usage)}"
		;;
	teardown)
		# SC2046: Quote this to prevent word splitting.
		# The state files hold one interface name per line, pass each one.
		# shellcheck disable=SC2046
		"${script_path}/netns-teardown.sh" $(cat "${state}" "${peer_state}" 2> /dev/null)
		rm -f "${state}" "${peer_state}"
		;;
	*)
		usage
		;;
esac
