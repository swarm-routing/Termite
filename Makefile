# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# Termite: the org's standard targets (swarm-routing/.github#11). Every org
# repo has these same target names, with this repo's own commands behind them;
# `org-sync check` verifies the names are present, never the recipes. Add
# repo-only targets at the end. `make help` lists everything with a `## ` note.

NS3_IMAGE ?= ghcr.io/swarm-routing/ns3-dev:latest-debug
PLATFORM  ?=
# container kind: the image's Dockerfile and its build arguments
DOCKERFILE ?= Dockerfile
BUILD_ARGS ?=
# swarm-core's core/ at the release swarm-core.lock names (its tag), for the include check.
SWARM_CORE_SRC ?= $(HOME)/.cache/swarm-routing/swarm-core
SWARM_CORE_REF ?= v2.3.0
# The ns-3 module swarm-core comes from swarm-routing/swarm-adapter-ns3, at the tag
# the `dependencies:` of .github/workflows/ns3.yml pins (read from it, never a branch).
SWARM_ADAPTER_REF ?= $(shell sed -nE 's#^[[:space:]]*swarm-core=swarm-routing/swarm-adapter-ns3@(v[^[:space:]]+)[[:space:]]*$$#\1#p' .github/workflows/ns3.yml | head -1)
# Its checkout for the ns-3 build: cloned at SWARM_ADAPTER_REF when missing;
# SWARM_ADAPTER_NS3=<checkout> builds on another one, as it is.
SWARM_ADAPTER_NS3 ?= $(CURDIR)/../swarm-adapter-ns3
NS3_RUN = docker run --rm -v "$(CURDIR):/src/termite:ro" -v "$(abspath $(SWARM_ADAPTER_NS3)):/src/swarm-adapter-ns3:ro" $(NS3_IMAGE) \
	ns3-build-contrib --strict-warnings --quality-modules termite

.DEFAULT_GOAL := help
.PHONY: help build test lint format check clean shell ci headers org-sync-check org-tools core-test swarm-core swarm-adapter dist

help: ## list the targets
	@awk 'BEGIN{FS=":.*## "} /^[a-zA-Z0-9_-]+:.*## /{printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)

build: swarm-adapter ## build what this repo ships
	$(NS3_RUN) swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3

test: core-test swarm-adapter ## the fast tests CI runs on every PR
	$(NS3_RUN) --test swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3

# CI's version (.github/workflows/core.yml, `ci / format`); CLANG_FORMAT=<binary> overrides it.
CLANG_FORMAT ?= clang-format-18
# The org .clang-format unless this repo ships its own, as CI's format check.
CLANG_STYLE = $(if $(wildcard .clang-format),file,file:$(ORG_DIR)/.clang-format)

lint: org-tools ## static checks, no changes
	git ls-files "*.h" "*.cc" "*.cpp" "*.hpp" | xargs -r "$(CLANG_FORMAT)" --style="$(CLANG_STYLE)" --dry-run --Werror

format: org-tools ## apply the formatters
	git ls-files "*.h" "*.cc" "*.cpp" "*.hpp" | xargs -r "$(CLANG_FORMAT)" --style="$(CLANG_STYLE)" -i

clean: ## remove build outputs
	rm -rf build dist

shell: ## an interactive shell in the dev image with this repo at /src
	@command -v docker >/dev/null || { echo "make shell: docker not found (Docker Desktop, Colima, or docker.io)" >&2; exit 127; }
	docker run --rm -it -v "$(CURDIR):/src" -w /src $(if $(PLATFORM),--platform $(PLATFORM)) $(NS3_IMAGE) bash

swarm-core:  # swarm-core at SWARM_CORE_REF (swarm-core.lock's tag), for the include check
	@[ -d "$(SWARM_CORE_SRC)/.git" ] || git init -q "$(SWARM_CORE_SRC)"
	@git -C "$(SWARM_CORE_SRC)" fetch -q --depth 1 https://github.com/swarm-routing/swarm-core $(SWARM_CORE_REF) && git -C "$(SWARM_CORE_SRC)" checkout -q --detach FETCH_HEAD

# swarm-adapter-ns3 at SWARM_ADAPTER_REF into SWARM_ADAPTER_NS3 when no checkout is there; warns when one is not at the tag.
# The tag is needed only to clone: a release archive (no .github/) builds on SWARM_ADAPTER_NS3 or takes SWARM_ADAPTER_REF=<tag>.
swarm-adapter:
	@[ -d "$(SWARM_ADAPTER_NS3)" ] || { [ -n "$(SWARM_ADAPTER_REF)" ] || { echo "make: no checkout at $(SWARM_ADAPTER_NS3), and no swarm-core=swarm-routing/swarm-adapter-ns3@<tag> line in .github/workflows/ns3.yml: pass SWARM_ADAPTER_NS3=<checkout> or SWARM_ADAPTER_REF=<tag>" >&2; exit 2; }; \
	  git clone -q -c advice.detachedHead=false --depth 1 --branch "$(SWARM_ADAPTER_REF)" https://github.com/swarm-routing/swarm-adapter-ns3 "$(SWARM_ADAPTER_NS3)"; }
	@[ -z "$(SWARM_ADAPTER_REF)" ] || [ "$$(git -C "$(SWARM_ADAPTER_NS3)" describe --tags --exact-match 2>/dev/null)" = "$(SWARM_ADAPTER_REF)" ] || echo "make: $(SWARM_ADAPTER_NS3) is not at $(SWARM_ADAPTER_REF) (ns3.yml's tag): building on it as it is" >&2

headers: org-tools swarm-core ## licence headers (org rule 1)
	"$(ORG_DIR)/tools/checks/check-headers.sh" --dual core/ --dual tools/bench/ --core core/ --core-dep "$(SWARM_CORE_SRC)/core" .

check: lint test headers org-sync-check ## everything CI gates on

ci: check ## exactly what CI runs

# core/ takes swarm-core from its vcpkg port (vcpkg.json, vcpkg-configuration.json):
# VCPKG_ROOT is a vcpkg checkout; SWARM_CORE_DIR=<swarm-core checkout>/core builds on it instead.
VCPKG_ROOT ?=
SWARM_CORE_DIR ?=
# one build directory per source: CMake reads the vcpkg toolchain only on a
# directory's first configure, so the two never share one
CORE_BUILD = build/core$(if $(SWARM_CORE_DIR),-local)
core-test: ## core/ alone, no ns-3: CMake (vcpkg toolchain) + ctest with CI's strict warnings
	@[ -n "$(SWARM_CORE_DIR)$(VCPKG_ROOT)" ] || { echo "make core-test: set VCPKG_ROOT (a vcpkg checkout) or SWARM_CORE_DIR (a swarm-core checkout's core/)" >&2; exit 2; }
	cmake -S core -B $(CORE_BUILD) $(if $(SWARM_CORE_DIR),-DSWARM_CORE_DIR=$(SWARM_CORE_DIR),-DSWARM_CORE_DIR= -DCMAKE_TOOLCHAIN_FILE=$(VCPKG_ROOT)/scripts/buildsystems/vcpkg.cmake) \
		&& cmake --build $(CORE_BUILD) && ctest --test-dir $(CORE_BUILD) --output-on-failure --no-tests=error

# The release asset for swarm-routing/.github's reusable-release.yml, which sets
# RELEASE_VERSION (locally: .cz.toml's version). A git archive of the commit, so
# only tracked files, deterministically: termite-<ver>/ with
# core/ with its LICENSE, ns3/, docs/,
# the licence files, CITATION.cff, README.md, AGENTS.md, the Makefile and CHANGELOG.md (once
# the first bump writes it).
RELEASE_VERSION ?= $(shell sed -n 's/^version = "\(.*\)"$$/\1/p' .cz.toml)
dist: ## the release asset in dist/: termite-<ver>.tar.gz
	rm -rf dist && mkdir -p dist
	git archive --format=tar.gz --prefix=termite-$(RELEASE_VERSION)/ -o dist/termite-$(RELEASE_VERSION).tar.gz HEAD \
		$$(git ls-tree --name-only HEAD core swarm-core.lock ns3 docs LICENSE LICENSE-MIT LICENSING.md CITATION.cff README.md AGENTS.md Makefile CHANGELOG.md)
	tar -tzf dist/termite-$(RELEASE_VERSION).tar.gz | grep -qx 'termite-$(RELEASE_VERSION)/core/LICENSE'
	tar -tzf dist/termite-$(RELEASE_VERSION).tar.gz | grep -qx 'termite-$(RELEASE_VERSION)/swarm-core.lock'

# org-sync:begin org-tools
# The org tooling (check-headers, org-sync): a shallow clone, refreshed to ORG_REF,
# by default the template commit .github/org-sync.lock pins, as CI checks (#586).
ORG_DIR   ?= $(HOME)/.cache/swarm-routing/dotgithub
ORG_REF   ?= $(or $(shell sed -nE 's/^commit = "([0-9a-f]{40})"[[:space:]]*$$/\1/p' .github/org-sync.lock 2>/dev/null),main)
# make pre-push TITLE='type(scope): subject': the PR title rule of reusable-pr-title.yml
export TITLE
TITLE_RE  := ^(feat|fix|docs|style|refactor|perf|test|build|ci|chore|revert)(\([a-z0-9._/-]+\))?!?: [^A-Z ](.*[^ ])?$$

.PHONY: org-tools org-sync-check pre-push

org-tools:  # the same templates CI checks against: refreshed to ORG_REF every time
	@[ -d "$(ORG_DIR)/.git" ] || { git init -q "$(ORG_DIR)" && git -C "$(ORG_DIR)" remote add origin https://github.com/swarm-routing/.github; }
	@git -C "$(ORG_DIR)" fetch -q --depth 1 origin $(ORG_REF) && git -C "$(ORG_DIR)" checkout -q --detach FETCH_HEAD

org-sync-check: org-tools ## org-managed files match the org templates
	python3 -I "$(ORG_DIR)/tools/org-sync/org_sync.py" check .

pre-push: check ## before every push: make check, then TITLE='type(scope): subject' (the PR title)
	@[ -n "$$TITLE" ] || { echo "make pre-push: pass TITLE='<the PR title>'" >&2; exit 2; }
	@printf '%s\n' "$$TITLE" | grep -Eq '$(TITLE_RE)' || { echo "PR title is not a lowercase Conventional Commit: $$TITLE" >&2; exit 1; }
	@echo "pre-push: ok ($$TITLE)"

.PHONY: doctor
doctor: ## this machine's tools against the versions CI runs (the org's tools/versions.env, go.mod), and the hosts the network steps need
	@$(MAKE) -s org-tools || echo "doctor: could not refresh $(ORG_DIR) (offline?): using it as it is" >&2
	@"$(ORG_DIR)/tools/doctor/doctor.sh" .

# ruff as reusable-python-ci.yml runs it (#997): the repository's own ruff config,
# else the org ruff.toml (from ORG_DIR); `ruff-setup` refreshes ORG_DIR and warns
# when the local ruff is not the org's RUFF_VERSION (tools/versions.env)
RUFF_CONFIG = $(if $(wildcard ruff.toml .ruff.toml)$(shell grep -qs '^\[tool\.ruff' pyproject.toml && echo own),,--config "$(ORG_DIR)/ruff.toml")
.PHONY: ruff-setup
ruff-setup:
	@$(MAKE) -s org-tools || echo "ruff-setup: could not refresh $(ORG_DIR) (offline?): using it as it is" >&2
	@want=$$(sed -n 's/^RUFF_VERSION=//p' "$(ORG_DIR)/tools/versions.env"); have=$$(ruff --version 2>/dev/null | cut -d' ' -f2); \
	  [ "$$have" = "$$want" ] || echo "ruff-setup: ruff $${have:-not found}, CI runs $$want: pip install ruff==$$want" >&2
# org-sync:end org-tools
