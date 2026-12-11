#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG

usage() {
	cat >&2 << EOF
USAGE: ${0##*/} <rte0>
	Check the length and contents of frames received by ccat_netdev.
	rx_frames sends frames with random contents from runt to full size on
	<rte0>, and the ccat netdev has to receive each of them unchanged.
EOF
	exit 1
}

ccat_netdev_name() {
	dmesg | sed -n 's/.*ccat_netdev: registered \([^ ]*\) as network device.*/\1/p' | tail -n 1
}

set -e
set -u

eval "$(cleanup init)"

readonly rte0="${1?Missing <rte0>$(usage)}"
ccat="$(ccat_netdev_name)"
readonly ccat
script_path="$(cd "$(dirname "${0}")" && pwd)"
readonly script_path

build_dir="$(mktemp -d)"
readonly build_dir
"${CLEANUP}/add" "rm -rf ${build_dir}"
cc -Wall -Wextra -Werror -O2 -o "${build_dir}/rx_frames" "${script_path}/rx_frames.c"

"${CLEANUP}/add" "${script_path}/netns-teardown.sh ${ccat} ${rte0}"
"${script_path}/netns-setup.sh" 1 "${ccat}"
"${script_path}/netns-setup.sh" 2 "${rte0}"
"${script_path}/netns-wait-peer.sh" 2 1

"${build_dir}/rx_frames" ns2 "${rte0}" ns1 "${ccat}"
