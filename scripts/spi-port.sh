#!/bin/sh
# Switch the TV HAT between the kernel's DVB-T/T2 driver and spidev, which tvhat uses. Lasts until the next boot.
#   sudo scripts/spi-port.sh open [spi0.0]     sudo scripts/spi-port.sh close [spi0.0]
set -eu
dev=${2:-spi0.0}
d=/sys/bus/spi/devices/$dev
node=/dev/spidev${dev#spi}
[ "$(id -u)" = 0 ] || { echo "run this with sudo" >&2; exit 1; }
[ -d "$d" ] || { echo "$d is missing: is SPI switched on?" >&2; exit 1; }
driver=$(basename "$(readlink "$d/driver" 2>/dev/null || echo none)")
case "${1:-}" in
open)
	case $driver in
	none|cxd2880|spidev) ;;
	*) echo "$dev belongs to another driver: $driver" >&2; exit 1;;
	esac
	modprobe spidev
	if [ "$driver" != spidev ]; then
		[ "$driver" = none ] || echo "$dev" > "$d/driver/unbind"
		echo spidev > "$d/driver_override"
		echo "$dev" > /sys/bus/spi/drivers/spidev/bind
	fi
	for _ in 1 2 3 4 5 6 7 8 9 10; do [ -e "$node" ] && break; sleep 0.1; done
	[ -z "${SUDO_UID:-}" ] || chown "$SUDO_UID" "$node"
	echo "$node is ready";;
close)
	[ "$driver" != spidev ] || echo "$dev" > "$d/driver/unbind"
	echo > "$d/driver_override"
	echo "$dev" > /sys/bus/spi/drivers_probe
	echo "$dev released";;
*)
	echo "usage: $0 open|close [spi0.0]" >&2; exit 64;;
esac
