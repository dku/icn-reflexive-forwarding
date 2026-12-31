#!/bin/bash
# Reflexive Forwarding end-to-end test against NFD (ndn-cxx stack).
#
# Scenarios exercised:
#   1. Basic exchange: TI -> RI (template path) -> RD -> TD.
#   2. Reflexive Data is NOT cached by the forwarder.
#   3. Template removed at TD: follow-up RI is processed normally (no template).
#   4. T_RETURN_PROHIBITED (Nack reason PROHIBITED) deletes the template.
set -u

# WORKSPACE: build tree (ndn-cxx install/, build-nfd/, build-ndn-cxx/, apps-go/)
# Defaults to the canonical workspace; override to run from a repo checkout.
ROOT="${WORKSPACE:-$(cd "$(dirname "$0")/.." && pwd)}"
WORK=/tmp/ndn-reflexive
CONF="$ROOT/tests/nfd-reflexive.conf"
NFD_BIN="$ROOT/build-nfd/bin/nfd"
PRODUCER_BIN="$ROOT/apps/rf-producer"
CONSUMER_BIN="$ROOT/apps/rf-consumer"
export DYLD_LIBRARY_PATH="$ROOT/install/lib"

mkdir -p "$WORK"
mkdir -p "$WORK/home"
export HOME="$WORK/home"

# One-time identity setup: command Interests (prefix registrations) are signed
# with the default identity of this HOME; the NFD config trusts any signer.
if [ ! -d "$HOME/.ndn" ]; then
  "$ROOT/build-ndn-cxx/bin/ndnsec" key-gen /demo/operator >/dev/null 2>&1 || true
fi

rm -f "$WORK/nfd.sock" "$WORK/nfd.log" "$WORK/producer.log" "$WORK/consumer.log"

pkill -f "ndn-reflexive/build-nfd/bin/nfd" 2>/dev/null || true
pkill -f "$PRODUCER_BIN" 2>/dev/null || true
pkill -f "$CONSUMER_BIN" 2>/dev/null || true
sleep 0.3

echo "== starting NFD =="
"$NFD_BIN" --config "$CONF" > "$WORK/nfd.log" 2>&1 &
NFD_PID=$!

for i in $(seq 1 50); do
  [ -S "$WORK/nfd.sock" ] && break
  sleep 0.1
done
if [ ! -S "$WORK/nfd.sock" ]; then
  echo "FAIL: NFD did not create the unix socket"
  cat "$WORK/nfd.log"
  kill "$NFD_PID" 2>/dev/null || true
  exit 1
fi

echo "== starting producer =="
"$PRODUCER_BIN" /demo/rf "unix://$WORK/nfd.sock" > "$WORK/producer.log" 2>&1 &
PRODUCER_PID=$!

for i in $(seq 1 50); do
  grep -q "PRODUCER-READY" "$WORK/producer.log" 2>/dev/null && break
  sleep 0.1
done
if ! grep -q "PRODUCER-READY" "$WORK/producer.log" 2>/dev/null; then
  echo "FAIL: producer did not become ready"
  cat "$WORK/producer.log"
  kill "$PRODUCER_PID" "$NFD_PID" 2>/dev/null || true
  exit 1
fi

echo "== running consumer =="
"$CONSUMER_BIN" /demo/rf "unix://$WORK/nfd.sock" > "$WORK/consumer.log" 2>&1
CONSUMER_STATUS=$?

kill "$PRODUCER_PID" 2>/dev/null || true
kill "$NFD_PID" 2>/dev/null || true
sleep 0.3

echo "== consumer output =="
cat "$WORK/consumer.log"
echo "== producer output =="
cat "$WORK/producer.log"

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

check "consumer completed all checks"          "ALL-CHECKS-PASSED"         "$WORK/consumer.log"
check "Trigger Interest created a template"     "reflexive-template-add"    "$WORK/nfd.log"
check "Reflexive Interest forwarded via template" "via-template"           "$WORK/nfd.log"
check "template removed upon Trigger Data"      "reflexive-template-remove" "$WORK/nfd.log"
check "follow-up RI processed without template" "no-template"               "$WORK/nfd.log"
check "PROHIBITED Nack deleted the template"    "delete-reflexive-template" "$WORK/nfd.log"
check "RD was not served from CS"               "RD-NOT-CACHED"             "$WORK/consumer.log"
check "producer saw PROHIBITED Nack"            "PROHIBITED-NACK-RECEIVED"  "$WORK/producer.log"

if [ "$PASS" -eq 1 ]; then
  echo "E2E-NFD: PASS"
  exit 0
else
  echo "E2E-NFD: FAIL"
  echo "== NFD log (tail) =="
  tail -60 "$WORK/nfd.log"
  exit 1
fi
