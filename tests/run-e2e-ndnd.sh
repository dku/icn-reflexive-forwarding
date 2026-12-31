#!/bin/bash
# Reflexive Forwarding end-to-end test against ndnd (Go stack).
#
# Scenarios exercised:
#   1. Basic exchange: TI -> RI (template path) -> RD -> TD.
#   2. Reflexive Data is NOT cached by the forwarder.
#   3. Template removed at TD: follow-up RI is processed normally (no template).
#   (ndnd has no Nacks, so T_RETURN_PROHIBITED is not exercised here.)
set -u

# WORKSPACE: build tree (ndn-cxx install/, build-nfd/, build-ndn-cxx/, apps-go/)
# Defaults to the canonical workspace; override to run from a repo checkout.
ROOT="${WORKSPACE:-$(cd "$(dirname "$0")/.." && pwd)}"
NDND_ROOT="$ROOT/ndnd"
WORK=/tmp/ndn-reflexive
CONF="$WORK/ndnd.json"
SOCK="$WORK/ndnd.sock"
PRODUCER_BIN="$ROOT/apps-go/rf-producer"
CONSUMER_BIN="$ROOT/apps-go/rf-consumer"
NDND_BIN="$ROOT/apps-go/ndnd"

mkdir -p "$WORK"
rm -f "$SOCK" "$WORK/ndnd.log" "$WORK/producer-go.log" "$WORK/consumer-go.log"

pkill -f "apps-go/ndnd" 2>/dev/null || true
pkill -f "apps-go/rf-" 2>/dev/null || true
sleep 0.3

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
(cd "$NDND_ROOT" && go build -o "$CONSUMER_BIN" ./apps/rfconsumer)

echo "== starting ndnd =="
"$NDND_BIN" fw run "$CONF" > "$WORK/ndnd.log" 2>&1 &
NDND_PID=$!

for i in $(seq 1 50); do
  [ -S "$SOCK" ] && break
  sleep 0.1
done
if [ ! -S "$SOCK" ]; then
  echo "FAIL: ndnd did not create the unix socket"
  cat "$WORK/ndnd.log"
  kill "$NDND_PID" 2>/dev/null || true
  exit 1
fi

echo "== starting producer =="
"$PRODUCER_BIN" "$SOCK" > "$WORK/producer-go.log" 2>&1 &
PRODUCER_PID=$!

for i in $(seq 1 50); do
  grep -q "PRODUCER-READY" "$WORK/producer-go.log" 2>/dev/null && break
  sleep 0.1
done
if ! grep -q "PRODUCER-READY" "$WORK/producer-go.log" 2>/dev/null; then
  echo "FAIL: producer did not become ready"
  cat "$WORK/producer-go.log"
  kill "$PRODUCER_PID" "$NDND_PID" 2>/dev/null || true
  exit 1
fi

echo "== running consumer =="
"$CONSUMER_BIN" "$SOCK" > "$WORK/consumer-go.log" 2>&1
CONSUMER_STATUS=$?

sleep 2
kill "$PRODUCER_PID" 2>/dev/null || true
kill "$NDND_PID" 2>/dev/null || true
sleep 0.3

echo "== consumer output =="
cat "$WORK/consumer-go.log"
echo "== producer output =="
cat "$WORK/producer-go.log"

PASS=1
check() {
  local what="$1" pattern="$2" file="$3"
  if grep -q "$pattern" "$file" 2>/dev/null; then
    echo "OK: $what"
  else
    echo "FAIL: $what (pattern: $pattern)"
    PASS=0
  fi
}

[ "$CONSUMER_STATUS" -eq 0 ] || { echo "FAIL: consumer exit status $CONSUMER_STATUS"; PASS=0; }

check "consumer completed all checks"           "ALL-CHECKS-PASSED"             "$WORK/consumer-go.log"
check "Trigger Interest created a template"      "Reflexive template added"      "$WORK/ndnd.log"
check "Reflexive Interest forwarded via template" "Reflexive Interest via template" "$WORK/ndnd.log"
check "template removed upon Trigger Data"       "Reflexive template removed"    "$WORK/ndnd.log"
check "follow-up RI processed without template"  "Reflexive Interest without template" "$WORK/ndnd.log"
check "RD was not served from CS"                "RD-NOT-CACHED"                 "$WORK/consumer-go.log"
check "producer saw follow-up Reflexive Data"    "GOT-RD-FOLLOWUP"               "$WORK/producer-go.log"

if [ "$PASS" -eq 1 ]; then
  echo "E2E-NDND: PASS"
  exit 0
else
  echo "E2E-NDND: FAIL"
  echo "== ndnd log (tail) =="
  tail -60 "$WORK/ndnd.log"
  exit 1
fi
