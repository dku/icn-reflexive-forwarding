# NDN-RF/1 wire profile

This implementation follows **draft-irtf-icnrg-reflexive-forwarding-02**
(Oran, Kutscher, Asaeda, Calvert, September 2025) for NDN. The draft defines
the protocol generically for CCNx and NDN but leaves the NDN TLV assignments
TBD (Section 8.2), so an NDN implementation needs its own profile.
`NDN-RF/1` is the profile implemented consistently by the ndn-cxx/NFD and
NDNd code in this repository; both stacks are byte-compatible with it (the
interop test proves it end to end).

## Name components

* **ReflexiveNameComponent** — new NDN Name component, TLV type **59 (0x3B)**.
  It is the Reflexive Name Segment of the draft and carries the Reflexive
  Name Prefix (RNP) as its TLV-VALUE. Type 59 is odd (critical) and is
  currently unassigned in the NDN TLV registry; it matches the value used by
  the existing NDN reference implementation
  (github.com/nflsjxc/Reflexive-Forwarding-NDN-demo).
* The component has no alternate URI form; it is rendered canonically as
  `59=<percent-escaped bytes>`.

## Reflexive and Trigger Interests

* **Reflexive Interest**: the RNP is the *first* (highest-order) component of
  the Interest Name (draft Section 4.3: the segment MUST be the first
  component of any Reflexive Interest). Suffix components name the object(s)
  the producer wants to fetch from the consumer.
* **Trigger Interest**: the RNP is the *last* (trailing) component of the
  Interest Name. This is approach 1 of the draft Section 4.3.1, also used by
  the Cefore forwarder. Trigger Interests with different RNPs have different
  names and are therefore never aggregated by the forwarder.
* **RNP values**: 16 random bytes (128 bits), generated fresh per Trigger
  Interest by the consumer (RFC 9562 UUID-style entropy).

## Nack reasons

* The draft's `T_RETURN_PROHIBITED` Interest Return code maps to a new NDN
  Nack reason, **PROHIBITED = 160**, added to ndn-cxx
  (`lp::NackReason::PROHIBITED`). NDNd implements no Nacks, so this part of
  the draft is ndn-cxx/NFD-only.

## PIT tokens

The draft's Forward/Reverse PIT Token elements (FPT/RPT) are an optional
enhancement for sharded PITs (Section 4.1). Both forwarders use name-based
PIT lookups, which the draft permits (Appendix B notes that the existing NDN
reference implementation does the same). The NDNLPv2 PIT tokens that NFD and
NDNd use internally for Data return routing are unrelated to FPT/RPT.

## Forwarder behavior (draft Sections 4.6 and 6.1)

Both forwarders implement the same semantics:

1. **Template PIT entry**: a Trigger Interest carrying an RNP creates a
   template entry keyed by the RNP that records the Trigger Interest PIT
   entry (weak references in NFD, in-thread pointers in NDNd). Multiple
   Trigger Interest PIT entries may share one template; the template never
   extends a PIT entry's lifetime.
2. **Reflexive Interest forwarding**: an Interest whose first component is a
   ReflexiveNameComponent is forwarded over the incoming face(s) recorded in
   the matching template, bypassing the FIB and the forwarding strategy.
   Without a matching template it is processed as a normal Interest (the
   draft's SHOULD clause).
3. **Lifetime inflation**: on a template match, each Trigger Interest PIT
   entry is extended so that its remaining lifetime is at least
   `MAX(IL_t, 1.5 * IL_r)`.
4. **Template removal**: forwarding the Trigger Data, or expiry of the
   Trigger Interest, deletes the template. A PROHIBITED Nack for a Reflexive
   Interest deletes the RNP from the Trigger Interest PIT entries and erases
   the template (NFD).
5. **Caching**: Reflexive Data is never inserted into the Content Store and
   Reflexive Interests are never answered from it (both are the draft's MAY
   clauses; skipping caching avoids stale exchange-scoped data entirely).

NDNd shards its PIT across forwarding threads; Trigger and Reflexive
Interests are pinned to forwarding thread 0 (`HashNameToFwThread`) so the
template table is per-thread and lock-free, following the draft's
recommendation to steer reflexive traffic to one PIT shard (Section 6.1.1).

## Build

Prerequisites: Xcode CLT, arm64 Homebrew Boost 1.90 and OpenSSL 3
(`/opt/homebrew`), Go 1.27+, ndn-cxx/NFD/ndnd checkouts with the patches
applied. See the repository README for the patch list.

```sh
# ndn-cxx (out-of-tree build)
export PKG_CONFIG_PATH=/opt/homebrew/lib/pkgconfig:/opt/homebrew/opt/openssl@3/lib/pkgconfig
cd <ndn-cxx>
./waf configure -o $WORKSPACE/build-ndn-cxx --prefix=$WORKSPACE/install \
  --boost-includes=/opt/homebrew/include --boost-libs=/opt/homebrew/lib \
  --with-openssl=/opt/homebrew/opt/openssl@3 --with-sqlite3=/opt/homebrew/opt/sqlite \
  --with-tests --with-examples
./waf build -j6 && ./waf install

# NFD (master, not 24.07: the latter predates the ndn-cxx 0.9 mgmt API)
cd <NFD>
export PKG_CONFIG_PATH=$WORKSPACE/install/lib/pkgconfig:/opt/homebrew/lib/pkgconfig:/opt/homebrew/opt/openssl@3/lib/pkgconfig
./waf configure -o $WORKSPACE/build-nfd --prefix=$WORKSPACE/install \
  --boost-includes=/opt/homebrew/include --boost-libs=/opt/homebrew/lib --without-websocket
./waf build -j6 --targets=nfd,nfdc     # skip the manpages step (local Sphinx too old)

# NDNd
cd <ndnd> && go build ./... && go test ./std/... ./fw/...

# end-to-end suites (from this repository)
make e2e-nfd WORKSPACE=$WORKSPACE
make e2e-ndnd WORKSPACE=$WORKSPACE
make interop WORKSPACE=$WORKSPACE
```

The test scripts use Unix sockets and TCP port 16363 only; they disable UDP
and WebSocket listeners in the test configs, so they do not disturb an NDNd
dev instance on ports 6363/9696.
