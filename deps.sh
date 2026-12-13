#!/usr/bin/env bash
#
# Install the protobuf build dependencies needed by Qt Protobuf on Pop!_OS.
#
# Qt ships the Protobuf module but not `protoc`, so this installs the
# compiler and C++ development headers/libs from the system packages.
#
# Usage: ./deps.sh

set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    SUDO=sudo
else
    SUDO=
fi

$SUDO apt-get update
$SUDO apt-get install -y protobuf-compiler libprotobuf-dev

command -v protoc >/dev/null && protoc --version
