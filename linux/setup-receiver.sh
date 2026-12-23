#!/bin/sh
# Builds and installs both roles on this Linux box, then sets up the receiver:  sudo sh linux/setup-receiver.sh
# Options go to eta-setup (--yes: take its choices).
set -eu
[ "$(id -u)" = 0 ] || { echo "run as root: sudo sh setup-receiver.sh"; exit 1; }
cd "$(dirname "$0")"
make -C ../eta-sender/linux install
exec sh ../eta-receiver/linux/setup-receiver.sh "$@"
