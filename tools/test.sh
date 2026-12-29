#!/usr/bin/env bash
# Linux or WSL. Only the Windows host tests exercise the ETW APIs.
set -euo pipefail
cd "$(dirname "$0")/.."
bin="build/sanitize"
mkdir -p "$bin"
build_test() {
  clang -std=c17 -O1 -g -Wall -Wextra -Werror -fno-omit-frame-pointer \
    -fsanitize=address,undefined -fno-sanitize-recover=all "$1/test/$2.c" -o "$bin/$2.exe"
}
if [[ -f rt54/src/r1t544.c ]]; then
  for name in test_probe test_route; do
    build_test rt54 "$name"
    "$bin/$name.exe"
  done
fi
if [[ -f typec/src/r1watch.c ]]; then
  build_test typec test_observer
  for mode in basic provider-fail driver-fail host-fail inventory-fail old-host host-race; do
    "$bin/test_observer.exe" "$mode"
    echo "PASS $mode"
  done
  python3 -B typec/test/test_decode.py "$bin"
elif [[ -f typec/src/r1typec.c ]]; then
  for name in contract adapter work worker replay; do
    build_test typec "$name"
    if [[ $name != replay ]]; then "$bin/$name.exe"; fi
  done
  python3 -B typec/test/portable.py "$bin/replay.exe"
  python3 -B typec/test/handoff.py "$bin/replay.exe"
elif [[ ! -f controller/Test-LinkEvents.ps1 ]]; then
  echo 'Unknown source layout' >&2
  exit 1
fi
echo "PASS AddressSanitizer and UndefinedBehaviorSanitizer"
