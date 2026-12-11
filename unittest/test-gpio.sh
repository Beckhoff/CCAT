#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (C) Beckhoff Automation GmbH & Co. KG
#
# Export every GPIO of ccat_gpio, drive it high and low and unexport it.

# for_each_gpio <attribute> [<value>]
# Write <value> to <attribute> of every GPIO. Without <value>, write the GPIO
# number to /sys/class/gpio/<attribute> (export, unexport).
for_each_gpio() {
	local _i="${base}"

	while test "${_i}" -lt "${last}"; do
		if test "$#" -eq 2; then
			printf '%s' "${2}" > "${gpioprefix}/gpio${_i}/${1}"
		else
			printf '%s' "${_i}" > "${gpioprefix}/${1}"
		fi
		_i=$((_i + 1))
	done
}

set -e
set -u

readonly gpioprefix=/sys/class/gpio
gpiochip="$(dmesg | sed -n 's/.*ccat_gpio: registered ccat_gpio as \(gpiochip[0-9]*\).*/\1/p' | tail -n 1)"
readonly gpiochip
base="$(cat "${gpioprefix}/${gpiochip}/base")"
readonly base
ngpio="$(cat "${gpioprefix}/${gpiochip}/ngpio")"
readonly ngpio
readonly last=$((base + ngpio))

for_each_gpio export
# Give udev time to handle the exported GPIOs, as the test always did.
sleep 1
for_each_gpio direction out
for_each_gpio value 1
# Keep the outputs high for a second, so they can be seen on the device.
sleep 1
for_each_gpio value 0
# Keep them low for a second, too.
sleep 1
for_each_gpio unexport
