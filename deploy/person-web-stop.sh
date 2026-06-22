#!/bin/sh
set -eu

killall person-webd 2>/dev/null || true
killall rkipc 2>/dev/null || true
