SHELL := /bin/bash

# WORKSPACE: the build tree containing install/ (ndn-cxx), build-ndn-cxx/,
# build-nfd/, apps-go/ (ndnd + Go app binaries), apps/ (C++ app binaries).
WORKSPACE ?= /Users/dku/Documents/ndn-reflexive

.PHONY: help patches test test-go test-cxx e2e-nfd e2e-ndnd interop clean

help:
	@echo "Targets:"
	@echo "  patches       regenerate the patch files from the upstream checkouts"
	@echo "                (edit PATCH_NDNCXX, PATCH_NFD, PATCH_NDND below)"
	@echo "  test-cxx      run the ndn-cxx TestReflexiveForwarding unit suite"
	@echo "  test-go       run the NDNd std/fw Go tests"
	@echo "  e2e-nfd       C++ apps over NFD"
	@echo "  e2e-ndnd      Go apps over ndnd"
	@echo "  interop       C++ consumer -> NFD -> TCP -> ndnd -> Go producer"
	@echo "  test          test-cxx test-go e2e-nfd e2e-ndnd interop"

# Upstream checkouts the patches were generated from (regeneration only)
PATCH_NDNCXX ?= /Users/dku/Documents/prj/ICN/ndn/ndn-cxx
PATCH_NFD    ?= $(WORKSPACE)/NFD-master
PATCH_NDND   ?= $(WORKSPACE)/ndnd

patches:
	git -C $(PATCH_NDNCXX) diff > $(CURDIR)/ndn-cxx/patches/ndn-cxx-reflexive.patch
	git -C $(PATCH_NFD)    diff > $(CURDIR)/NFD/patches/NFD-reflexive.patch
	git -C $(PATCH_NDND)   diff > $(CURDIR)/ndnd/patches/ndnd-reflexive.patch
	@echo "Patches regenerated (check they still match the tracked upstream commits)."

test-cxx:
	$(WORKSPACE)/build-ndn-cxx/unit-tests -t TestReflexiveForwarding

test-go:
	cd $(WORKSPACE)/ndnd && go test ./std/... ./fw/...

e2e-nfd:
	WORKSPACE=$(WORKSPACE) $(CURDIR)/tests/run-e2e-nfd.sh

e2e-ndnd:
	WORKSPACE=$(WORKSPACE) $(CURDIR)/tests/run-e2e-ndnd.sh

interop:
	WORKSPACE=$(WORKSPACE) $(CURDIR)/tests/run-interop.sh

test: test-cxx test-go e2e-nfd e2e-ndnd interop

clean:
	rm -rf /tmp/ndn-reflexive
