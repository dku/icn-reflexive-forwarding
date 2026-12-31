#!/bin/bash
# Reflexive Forwarding interop test:
# C++ consumer -> NFD -> (TCP) -> ndnd -> Go producer.
set -u

# WORKSPACE: build tree (ndn-cxx install/, build-nfd/, build-ndn-cxx/, apps-go/)
# Defaults to the canonical workspace; override to run from a repo checkout.
ROOT="${WORKSPACE:-$(cd "$(dirname "$0")/.." && pwd)}"
NDND_ROOT="$ROOT/ndnd"
WORK=/tmp/ndn-reflexive
NDND_SOCK="$WORK/ndnd.sock"
NFD_SOCK="$WORK/nfd.sock"
NDND_CONF="$WORK/ndnd-interop.json"
NFD_CONF="$ROOT/tests/nfd-reflexive.conf"
NFD_BIN="$ROOT/build-nfd/bin/nfd"
NFDC_BIN="$ROOT/build-nfd/bin/nfdc"
NDND_BIN="$ROOT/apps-go/ndnd"
PRODUCER_BIN="$ROOT/apps-go/rf-producer"
CONSUMER_BIN="$ROOT/apps/rf-interop-consumer"
export DYLD_LIBRARY_PATH="$ROOT/install/lib"
export HOME="$WORK/home"

mkdir -p "$WORK"
mkdir -p "$HOME"

pkill -f "apps-go/ndnd" 2>/dev/null || true
pkill -f "apps-go/rf-" 2>/dev/null || true
pkill -f "ndn-reflexive/build-nfd/bin/nfd" 2>/dev/null || true
# Previous aborted runs may have orphaned an ndnd that still holds the
# interop TCP port; reclaim it.
for pid in $(lsof -tiTCP:16363 -sTCP:LISTEN 2>/dev/null); do
  kill "$pid" 2>/dev/null || true
done
rm -f "$NDND_SOCK" "$NFD_SOCK" "$WORK/ndnd-interop.log" "$WORK/nfd-interop.log" "$WORK/interop-consumer.log" "$WORK/interop-producer.log"
sleep 0.3

cleanup() {
  kill "$PRODUCER_PID" "$NDND_PID" "$NFD_PID" 2>/dev/null || true
  pkill -f "$NDND_BIN" 2>/dev/null || true
  pkill -f "$PRODUCER_BIN" 2>/dev/null || true
}
trap cleanup EXIT
NDND_PID=""
PRODUCER_PID=""
NFD_PID=""

cat > "$NDND_CONF" <<EOF
{
  "core": {
    "log_level": "TRACE"
  },
  "faces": {
    "unix": {
      "socket_path": "$NDND_SOCK"
    },
    "tcp": {
      "enabled": true,
      "port_unicast": 16363
    },
    "udp": {
      "enabled_unicast": false,
      "enabled_multicast": false
    },
    "websocket": {
      "enabled": false
    }
  },
  "fw": {
    "threads": 2
  }
}
EOF

(cd "$NDND_ROOT" && go build -o "$NDND_BIN" ./cmd/ndnd)
(cd "$NDND_ROOT" && go build -o "$PRODUCER_BIN" ./apps/rfproducer)
export PKG_CONFIG_PATH="$ROOT/install/lib/pkgconfig"
# The build may run under Rosetta (e.g. an x86_64 GNU make spawns translated
# shells, and the universal clang then defaults to the x86_64 target); force
# the native architecture so we link against the native libraries.
CLANG_ARCH=""
[ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = "1" ] && CLANG_ARCH="-arch arm64"
clang++ $CLANG_ARCH -std=c++17 $(pkg-config --cflags libndn-cxx) "$ROOT/apps/rf-interop-consumer.cpp" $(pkg-config --libs libndn-cxx) -o "$CONSUMER_BIN"

echo "== starting ndnd (TCP 16363) =="
"$NDND_BIN" fw run "$NDND_CONF" > "$WORK/ndnd-interop.log" 2>&1 &
NDND_PID=$!

for i in $(seq 1 50); do
  [ -S "$NDND_SOCK" ] && break
  sleep 0.1
done
[ -S "$NDND_SOCK" ] || { echo "FAIL: ndnd socket"; cat "$WORK/ndnd-interop.log"; exit 1; }

echo "== starting Go producer =="
"$PRODUCER_BIN" "$NDND_SOCK" > "$WORK/interop-producer.log" 2>&1 &
PRODUCER_PID=$!
for i in $(seq 1 50); do
  grep -q "PRODUCER-READY" "$WORK/interop-producer.log" 2>/dev/null && break
  sleep 0.1
done
grep -q "PRODUCER-READY" "$WORK/interop-producer.log" || { echo "FAIL: producer"; cat "$WORK/interop-producer.log"; exit 1; }

echo "== starting NFD =="
"$NFD_BIN" --config "$NFD_CONF" > "$WORK/nfd-interop.log" 2>&1 &
NFD_PID=$!
for i in $(seq 1 50); do
  [ -S "$NFD_SOCK" ] && break
  sleep 0.1
done
[ -S "$NFD_SOCK" ] || { echo "FAIL: nfd socket"; cat "$WORK/nfd-interop.log"; exit 1; }

echo "== connecting NFD to ndnd =="
export NDN_CLIENT_TRANSPORT="unix://$NFD_SOCK"
NFDC_OUT=$("$NFDC_BIN" face create "tcp4://127.0.0.1:16363" 2>&1)
echo "$NFDC_OUT"
FACE_ID=$(echo "$NFDC_OUT" | grep -o 'id=[0-9]*' | head -1 | cut -d= -f2)
echo "face id=$FACE_ID"
[ -n "$FACE_ID" ] || { echo "FAIL: face create"; cat "$WORK/nfd-interop.log"; exit 1; }
"$NFDC_BIN" route add /demo/rf "$FACE_ID" >/dev/null 2>&1

echo "== running C++ interop consumer =="
"$CONSUMER_BIN" /demo/rf "unix://$NFD_SOCK" > "$WORK/interop-consumer.log" 2>&1
CONSUMER_STATUS=$?

kill "$PRODUCER_PID" "$NDND_PID" "$NFD_PID" 2>/dev/null || true
sleep 0.3

echo "== consumer output =="
cat "$WORK/interop-consumer.log"
echo "== producer output =="
cat "$WORK/interop-producer.log"

PASS=1
grep -q "INTEROP-OK" "$WORK/interop-consumer.log" || { echo "FAIL: INTEROP-OK missing"; PASS=0; }
grep -q "Reflexive template added" "$WORK/ndnd-interop.log" || { echo "FAIL: ndnd template missing"; PASS=0; }
grep -q "reflexive-template-add" "$WORK/nfd-interop.log" || { echo "FAIL: nfd template missing"; PASS=0; }
grep -q "via-template" "$WORK/nfd-interop.log" || { echo "FAIL: nfd via-template missing"; PASS=0; }
grep -q "Reflexive Interest via template" "$WORK/ndnd-interop.log" || { echo "FAIL: ndnd via-template missing"; PASS=0; }

if [ "$PASS" -eq 1 ]; then
  echo "INTEROP: PASS"
  exit 0
else
  echo "INTEROP: FAIL"
  echo "== NFD log tail =="
  tail -40 "$WORK/nfd-interop.log"
  echo "== ndnd log tail =="
  tail -40 "$WORK/ndnd-interop.log"
  exit 1
fi
