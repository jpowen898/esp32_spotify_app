#!/usr/bin/env bash
# Build the CastClient host test and run it against a Cast device on the LAN.
# Usage: tools/cast_host_test.sh <host> <status | hold <seconds> | volume <level> | launch <appId>>
# Needs g++, libssl-dev, and managed_components/ from a prior `idf.py reconfigure` or build.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/build/host"
bin="$out/cast_host_test"
json="$root/managed_components/johboh__nlohmann-json/single_include"
sources=("$root/components/cast/CastClient.cpp" "$root/components/cast/host_test/main.cpp")

rebuild=0
for file in "${sources[@]}" "$root/components/cast/CastClient.hpp"; do
    if [[ ! -x "$bin" || "$file" -nt "$bin" ]]; then
        rebuild=1
    fi
done
if [[ "$rebuild" == 1 ]]; then
    mkdir -p "$out"
    g++ -std=c++20 -O1 -Wall -Wextra -I"$root/components/cast/host_test" \
        -I"$root/components/cast" -I"$json" "${sources[@]}" -lssl -lcrypto -o "$bin"
fi

exec "$bin" "$@"
