#!/bin/bash
# Reflexive Forwarding interop tests for the ndn-clj port (NDN-RF/1 wire
# profile), housed in this repository under ndn-clj/.
#
# Runs both interop directions through a patched NDNd forwarder:
#
#   Direction 1: ndn-clj consumer -> NDNd -> Go producer (rfproducer)
#   Direction 2: Go consumer (rfconsumer) -> NDNd -> ndn-clj producer
#
# The Go apps are the reference implementation in this repository
# (apps/rfproducer and apps/rfconsumer); the NDNd forwarder must be a
# source checkout with the reflexive-forwarding patches applied
# (ndnd/patches/ndnd-reflexive.patch + the ndnd/ files copied in, or the
# ndnd tree of a prepared workspace).
#
# Each direction runs on its own NDNd instance (Unix socket + a dedicated
# UDP listener). The UDP test ports 16367/16368 and the socket under /tmp
# are reclaimed first; NDNd's dev ports 6363/9696 are never touched.
#
# Usage: interop/rf-interop.sh [NDND_ROOT]
#   NDND_ROOT defaults to $HOME/Documents/ndn-reflexive/ndnd.
#   go and clojure must be on PATH.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"   # ndn-clj checkout (in this repository)
NDND_ROOT="${1:-${NDND_ROOT:-$HOME/Documents/ndn-reflexive/ndnd}}"
WORK=/tmp/ndn-reflexive-clj
SOCK="$WORK/ndnd.sock"
CONF="$WORK/ndnd.json"
NDND_PORT=16367
CLJ_PORT=16368
NDND_BIN="$WORK/ndnd"
RF_PRODUCER_BIN="$WORK/rfproducer"
RF_CONSUMER_BIN="$WORK/rfconsumer"
CLJ_RUN="clojure -J-Djava.net.preferIPv4Stack=true -Sdeps '{:paths [\"src\" \"examples\"]}' -M -m"

mkdir -p "$WORK"

NDND_PID=""
GO_APP_PID=""
CLJ_PID=""
cleanup() {
  [ -n "$NDND_PID" ] && kill "$NDND_PID" 2>/dev/null || true
  [ -n "$GO_APP_PID" ] && kill "$GO_APP_PID" 2>/dev/null || true
  [ -n "$CLJ_PID" ] && kill "$CLJ_PID" 2>/dev/null || true
  pkill -f "ndn-reflexive-clj/ndnd" 2>/dev/null || true
  pkill -f "ndn-reflexive-clj/rf" 2>/dev/null || true
}
trap cleanup EXIT

# Reclaim the test ports and socket from earlier aborted runs.
for pid in $(lsof -tiUDP:$NDND_PORT 2>/dev/null); do kill "$pid" 2>/dev/null || true; done
for pid in $(lsof -tiUDP:$CLJ_PORT 2>/dev/null); do kill "$pid" 2>/dev/null || true; done
rm -f "$SOCK" "$WORK"/*.log
sleep 0.3

echo "== building (Go: patched NDNd + reference apps) =="
(cd "$NDND_ROOT" && go build -o "$NDND_BIN" ./cmd/ndnd) \
  || { echo "FAIL: ndnd build (NDND_ROOT=$NDND_ROOT)"; exit 1; }
(cd "$NDND_ROOT" && go build -o "$RF_PRODUCER_BIN" ./apps/rfproducer) \
  || { echo "FAIL: rfproducer build"; exit 1; }
(cd "$NDND_ROOT" && go build -o "$RF_CONSUMER_BIN" ./apps/rfconsumer) \
  || { echo "FAIL: rfconsumer build"; exit 1; }

start_ndnd() {
  cat > "$CONF" <<EOF
{
  "core": {
    "log_level": "TRACE"
  },
  "faces": {
    "unix": {
      "socket_path": "$SOCK"
    },
    "udp": {
      "enabled_unicast": true,
      "port_unicast": $NDND_PORT,
      "enabled_multicast": false
    },
    "tcp": {
      "enabled": false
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
  "$NDND_BIN" fw run "$CONF" > "$WORK/ndnd.log" 2>&1 &
  NDND_PID=$!
  for _ in $(seq 1 50); do
    [ -S "$SOCK" ] && break
    sleep 0.1
  done
  if [ ! -S "$SOCK" ]; then
    echo "FAIL: ndnd did not create the unix socket"
    cat "$WORK/ndnd.log"
    exit 1
  fi
}

stop_ndnd() {
  [ -n "$NDND_PID" ] && kill "$NDND_PID" 2>/dev/null || true
  [ -n "$NDND_PID" ] && wait "$NDND_PID" 2>/dev/null || true
  NDND_PID=""
  rm -f "$SOCK"
  sleep 0.2
}

wait_for() {
  local what="$1" pattern="$2" file="$3"
  for _ in $(seq 1 100); do
    grep -q "$pattern" "$file" 2>/dev/null && return 0
    sleep 0.1
  done
  echo "FAIL: $what did not become ready (pattern: $pattern)"
  cat "$file"
  return 1
}

PASS=1
check() {
  local what="$1" pattern="$2" file="$3"
  if grep -q "$pattern" "$file" 2>/dev/null; then
    echo "  OK: $what"
  else
    echo "  FAIL: $what (pattern: $pattern)"
    PASS=0
  fi
}

# ---------------------------------------------------------------------------
# Direction 1: icn-clj consumer -> NDNd -> Go producer
# ---------------------------------------------------------------------------
echo "== Direction 1: icn-clj consumer -> NDNd -> Go producer =="
start_ndnd

"$RF_PRODUCER_BIN" "$SOCK" > "$WORK/producer-go.log" 2>&1 &
GO_APP_PID=$!
wait_for "Go producer" "PRODUCER-READY" "$WORK/producer-go.log" || { stop_ndnd; exit 1; }

( cd "$ROOT" && eval "$CLJ_RUN rf-consumer 127.0.0.1 $NDND_PORT" ) > "$WORK/consumer-clj.log" 2>&1
CLJ_STATUS=$?
kill "$GO_APP_PID" 2>/dev/null || true; GO_APP_PID=""
stop_ndnd

echo "  -- consumer (icn-clj) --"
cat "$WORK/consumer-clj.log"
echo "  -- producer (Go) --"
cat "$WORK/producer-go.log"

[ "$CLJ_STATUS" -eq 0 ] || { echo "FAIL: icn-clj consumer exit status $CLJ_STATUS"; PASS=0; }
check "consumer completed all checks"          "ALL-CHECKS-PASSED"            "$WORK/consumer-clj.log"
check "Trigger Interest created a template"    "Reflexive template added"      "$WORK/ndnd.log"
check "Reflexive Interest via template"        "Reflexive Interest via template" "$WORK/ndnd.log"
check "template removed upon Trigger Data"     "Reflexive template removed"    "$WORK/ndnd.log"
check "RD was not served from CS"              "RD-NOT-CACHED"                 "$WORK/consumer-clj.log"
check "Go producer answered the Trigger"       "SENT-TD"                       "$WORK/producer-go.log"

# ---------------------------------------------------------------------------
# Direction 2: Go consumer -> NDNd -> icn-clj producer
# ---------------------------------------------------------------------------
echo "== Direction 2: Go consumer -> NDNd -> icn-clj producer =="
start_ndnd

( cd "$ROOT" && eval "$CLJ_RUN rf-producer $CLJ_PORT" ) > "$WORK/producer-clj.log" 2>&1 &
CLJ_PID=$!
wait_for "icn-clj producer" "PRODUCER-READY" "$WORK/producer-clj.log" || { stop_ndnd; exit 1; }

NDN_CLIENT_TRANSPORT="unix://$SOCK" "$NDND_BIN" fw route-add \
  prefix=/demo/rf face="udp4://127.0.0.1:$CLJ_PORT" > "$WORK/route-add.log" 2>&1 \
  || { echo "FAIL: route-add"; cat "$WORK/route-add.log"; stop_ndnd; exit 1; }

"$RF_CONSUMER_BIN" "$SOCK" > "$WORK/consumer-go.log" 2>&1
GO_STATUS=$?
# let the follow-up exchange (RI sent 3s after the TD) finish
sleep 1
kill "$CLJ_PID" 2>/dev/null || true; CLJ_PID=""
stop_ndnd

echo "  -- consumer (Go) --"
cat "$WORK/consumer-go.log"
echo "  -- producer (icn-clj) --"
cat "$WORK/producer-clj.log"

[ "$GO_STATUS" -eq 0 ] || { echo "FAIL: Go consumer exit status $GO_STATUS"; PASS=0; }
check "Go consumer completed all checks"       "ALL-CHECKS-PASSED"            "$WORK/consumer-go.log"
check "RD was not served from CS"              "RD-NOT-CACHED"                 "$WORK/consumer-go.log"
check "icn-clj producer saw the Trigger"       "GOT-TI"                        "$WORK/producer-clj.log"
check "icn-clj producer answered with Trigger Data" "SENT-TD"                  "$WORK/producer-clj.log"
check "icn-clj producer saw the Reflexive Data" "GOT-RD "                      "$WORK/producer-clj.log"
check "follow-up RI processed without template" "Reflexive Interest without template" "$WORK/ndnd.log"
check "icn-clj producer saw the follow-up Reflexive Data" "GOT-RD-FOLLOWUP"    "$WORK/producer-clj.log"

if [ "$PASS" -eq 1 ]; then
  echo "RF-INTEROP: PASS"
  exit 0
else
  echo "RF-INTEROP: FAIL"
  echo "== ndnd log (tail) =="
  tail -40 "$WORK/ndnd.log"
  exit 1
fi
