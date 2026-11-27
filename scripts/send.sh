#!/bin/sh
# Builds SaveGram in Docker and starts it on the Switch over the network with nxlink.
# Usage: scripts/send.sh <switch-ip>
# Before you run it: open the Homebrew Menu on the Switch and push Y (netloader).
# The script tries again every 3 s until the netloader accepts the app.
# The app log shows in this terminal. scripts/devlink.py also saves it and the screenshots
# in build/devlink, and sends the commands of build/devlink/in.txt. Push Ctrl+C to stop.
set -e
[ -n "$1" ] || { echo "Usage: $0 <switch-ip>"; exit 1; }
cd "$(dirname "$0")/.."
src=$(pwd -W 2>/dev/null || pwd)  # Git Bash gives a Windows path that Docker accepts
docker() { MSYS_NO_PATHCONV=1 command docker "$@"; }

# Build in /work: link fails with "No space left on device" on a Windows bind mount.
docker run --rm -v "$src:/src" devkitpro/devkita64 sh -c \
    "cp -r /src /work && cd /work && rm -rf .git .agent build && make -s && cp SaveGram.nro /src/"

# The app connects to port 28771 of this PC. Listen here, not in Docker: the Switch connects to
# the PC address, and a port that Docker publishes there was not reliable in a test.
python -u scripts/devlink.py &
trap 'kill $! 2>/dev/null' EXIT

# Do not test the port with another tool: an empty connection stops the netloader.
until docker run --rm -v "$src:/src" devkitpro/devkita64 nxlink -a "$1" /src/SaveGram.nro; do sleep 3; done
wait
