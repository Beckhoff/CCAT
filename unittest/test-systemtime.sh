#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG
#
# Switch the kernel clocksource to ccat_systemtime and back.

# Restore the original clocksource on interruption or exit.
cleanup() {
	printf '%s' "${old_clock}" > "${current_clocksource}"
}

set -e
set -u

printf '%s running...\n' "${0}" >&2

readonly current_clocksource=/sys/devices/system/clocksource/clocksource0/current_clocksource
old_clock="$(cat "${current_clocksource}")"
readonly old_clock
trap cleanup INT TERM EXIT

printf 'ccat0' > "${current_clocksource}"
test "$(cat "${current_clocksource}")" = ccat0
printf '%s done.\n' "${0}" >&2
