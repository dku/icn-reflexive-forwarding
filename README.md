# icn-reflexive-forwarding

Reflexive Forwarding for NDN, implementing the latest revision of
**draft-irtf-icnrg-reflexive-forwarding** (Oran, Kutscher, Asaeda, Calvert,
September 2025) in four places:

* **ndn-cxx** — protocol support in the C++ library,
* **NFD** — forwarder behavior in the NDN Forwarding Daemon (C++),
* **NDNd** — protocol support plus forwarder behavior in the NDNd (formerly
  ndn-go) Go implementation,
* **icn-clj** — a Clojure implementation of the NDN-RF/1 wire profile in
  `ndn-clj/`, built on the [icn-clj](https://github.com/dku/icn-clj) NDN
  library and interop-tested against the Go reference apps.

The draft leaves the NDN packet encoding open ("TBD"); this repository pins an
experimental profile, **NDN-RF/1**, documented in [PROFILE.md](PROFILE.md).

## What is in this repository

This repository contains the original code only; it does not contain copies of
the upstream source trees (see [THIRD-PARTY.md](THIRD-PARTY.md)):

| Path | Content |
| --- | --- |
| `ndn-cxx/reflexive-forwarding.hpp` | new ndn-cxx header: RNP generation, Trigger/Reflexive Interest helpers |
| `ndn-cxx/tests/reflexive-forwarding.t.cpp` | ndn-cxx unit tests |
| `ndn-cxx/patches/ndn-cxx-reflexive.patch` | patch for `tlv.hpp`, `name-component.hpp`, `lp/nack-header.*` (adds `ReflexiveNameComponent` type 59 and `NackReason::PROHIBITED` 160) |
| `NFD/daemon/table/reflexive-template.hpp` | new NFD template PIT table (GPL-3.0) |
| `NFD/patches/NFD-reflexive.patch` | patch for the NFD forwarder pipelines (`daemon/fw/forwarder.*`, `forwarder-counters.hpp`, `table/pit-entry.hpp`) |
| `ndnd/fw/table/reflexive.go`, `std/ndn/spec_2022/reflexive.go` | new NDNd code (template table, Interest/RNP helpers) |
| `ndnd/fw/table/reflexive_test.go`, `std/encoding/reflexive_test.go` | NDNd unit tests |
| `ndnd/patches/ndnd-reflexive.patch` | patch for `std/encoding/component.go`, `std/encoding/name_pattern.go`, `fw/table/pit-cs.go`, `fw/fw/thread.go` |
| `apps/` | C++ test applications (`rf-producer`, `rf-consumer`, `rf-interop-consumer`) |
| `ndnd/apps/` | Go test applications (`rfproducer`, `rfconsumer`) |
| `tests/` | end-to-end and interop test scripts (NFD config included) |

## Applying the patches

The patches are `git diff` output against specific upstream revisions:

| Patch | Applies to |
| --- | --- |
| `ndn-cxx/patches/ndn-cxx-reflexive.patch` | ndn-cxx master, commit `bde4af4d` (`ndn-cxx-0.9.0-32-gbde4af4d`) |
| `NFD/patches/NFD-reflexive.patch` | NFD master, commit `23c53535` |
| `ndnd/patches/ndnd-reflexive.patch` | NDNd v1.5.3 |

```sh
git -C <ndn-cxx> apply /path/to/icn-reflexive-forwarding/ndn-cxx/patches/ndn-cxx-reflexive.patch
git -C <NFD>     apply /path/to/icn-reflexive-forwarding/NFD/patches/NFD-reflexive.patch
git -C <ndnd>    apply /path/to/icn-reflexive-forwarding/ndnd/patches/ndnd-reflexive.patch
```

Then copy the new files into their places (`ndn-cxx/reflexive-forwarding.hpp`
next to the other ndn-cxx headers, `ndn-cxx/tests/...` into the unit test
directory, `NFD/daemon/table/reflexive-template.hpp` into `daemon/table/`, and
the `ndnd/` files into the corresponding NDNd directories).

## Build and test

See the build instructions and forwarder-behavior summary in
[PROFILE.md](PROFILE.md) and the `Makefile`. The end-to-end suites exercise:

* the basic exchange (Trigger Interest -> Reflexive Interest -> Reflexive
  Data -> Trigger Data) through the template path,
* that Reflexive Data is not cached,
* that the template is removed when Trigger Data is forwarded,
* that follow-up Reflexive Interests are then processed normally, and
* (NFD only) that a consumer's `PROHIBITED` Nack deletes the template
  (`T_RETURN_PROHIBITED`).

A mixed-stack interop test runs a C++ consumer through NFD and an NDNd
forwarder against a Go producer over TCP.

```sh
make e2e-nfd WORKSPACE=/path/to/build-workspace   # C++ apps over NFD
make e2e-ndnd                                      # Go apps over ndnd
make interop                                       # C++ -> NFD -> ndnd -> Go
```

## License

Original code: MIT (see [LICENSE](LICENSE)). The NFD patch and
`NFD/daemon/table/reflexive-template.hpp` are derived from NFD (GPL-3.0), and
the ndn-cxx patch and header from ndn-cxx (LGPL-3.0); see
[THIRD-PARTY.md](THIRD-PARTY.md) for details.
