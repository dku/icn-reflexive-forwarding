# icn-clj Reflexive Forwarding implementation (NDN-RF/1)

Reflexive Forwarding for NDN (draft-irtf-icnrg-reflexive-forwarding-02)
in Clojure, implementing the NDN-RF/1 wire profile (see the repository
`PROFILE.md`): ReflexiveNameComponent type 59 (0x3B), Reflexive Interest
with a leading RNC, Trigger Interest with a trailing RNC, Reflexive and
Trigger Data. Byte-compatible with the ndn-cxx (`ndn-cxx/`) and ndn-go
(`apps/`) implementations in this repository; the interop suite proves
both directions against the Go reference apps through a patched NDNd
forwarder.

Built on the [icn-clj](https://github.com/dku/icn-clj) NDN library
(pinned git dependency in `deps.edn`). The namespace is
`icn-clj.reflexive` and it lives here, in the protocol repository,
following the RICE port precedent (`icn-rice/ndn-clj`); consumers add
this directory as a git dependency (`:deps/root "ndn-clj"`).

## Namespaces

| Namespace | Purpose |
|---|---|
| `icn-clj.reflexive` | RNC/RNC-predicates, RNP extraction, Trigger/Reflexive Interest and Data builders, a DigestSha256 signer, and the exchange drivers `rf-fetch!` (consumer: TI -> answer RI with RD -> collect TD, `:probe?` verifies RD-not-cached) and `rf-serve!` (producer: TI -> RI, RD -> TD, optional follow-up RI), over UDP or stream faces |

## Run

```sh
clojure -J-Djava.net.preferIPv4Stack=true -M:test     # unit tests
interop/rf-interop.sh                                  # Go interop (both directions)
```

The interop suite needs a patched NDNd source checkout (`NDND_ROOT`,
default `$HOME/Documents/ndn-reflexive/ndnd`); it builds NDNd and the Go
reference apps itself. The UDP test ports 16367/16368 are reclaimed
first; NDNd's dev ports 6363/9696 are never touched.

## Examples

`examples/rf_producer.clj` and `examples/rf_consumer.clj` are the Clojure
sides of the interop exchange (`clojure -M:rf-producer` /
`clojure -M:rf-consumer`); they print the same milestones as the Go
reference apps so the interop script can compare the two directions.
