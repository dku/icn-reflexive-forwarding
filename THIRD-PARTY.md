# Third-party components

This repository does not contain copies of the upstream source trees. It
contains original code and patches (`git diff` output) against the following
upstream projects; each file carries the license of its origin:

| Component | License | Use |
|---|---|---|
| [ndn-cxx](https://github.com/named-data/ndn-cxx) | LGPL-3.0 | `ndn-cxx/reflexive-forwarding.hpp`, `ndn-cxx/tests/reflexive-forwarding.t.cpp` are new LGPL-3.0 files for ndn-cxx; `ndn-cxx/patches/ndn-cxx-reflexive.patch` is a diff derived from ndn-cxx and is provided under the LGPL-3.0. The patch applies to ndn-cxx master commit `bde4af4d`. |
| [NFD](https://github.com/named-data/NFD) | GPL-3.0 | `NFD/daemon/table/reflexive-template.hpp` is a new GPL-3.0 NFD component; `NFD/patches/NFD-reflexive.patch` is a diff derived from NFD and is provided under the GPL-3.0. The patch applies to NFD master commit `23c53535`. |
| [NDNd](https://github.com/named-data/ndnd) | MIT | The `ndnd/` directory contains new MIT files for NDNd and `ndnd/patches/ndnd-reflexive.patch`, a diff derived from NDNd (MIT). The patch applies to NDNd v1.5.3. |

Distributions of compiled C++ binaries that include ndn-cxx must comply with
the LGPL-3.0 (including the relinking requirement), and binaries that include
NFD must comply with the GPL-3.0.

The draft
[draft-irtf-icnrg-reflexive-forwarding](https://datatracker.ietf.org/doc/draft-irtf-icnrg-reflexive-forwarding/)
is an IETF Contribution; see the IETF IPR policy
(https://www.ietf.org/ipr/).
