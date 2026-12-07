#!/bin/sh
# Integration tests: drive mdb on the test program with scripted commands.
# Usage: tests/integration.sh ./mdb [wrapper...]
set -u
APP=$1
shift
case "$APP" in
    /*) ;;
    *) APP="$(pwd)/$APP" ;;
esac
HERE=$(cd "$(dirname "$0")" && pwd)
exec python3 "$HERE/integration.py" "$APP" "$(pwd)/build/target" "$@"
