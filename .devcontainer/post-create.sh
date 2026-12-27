#!/usr/bin/env bash
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# Dev container post-create (#146): build this repository's ns-3 module on the
# image's warm ns-3 tree and run its suite, as CI does.
#
# Nothing here names a repository: the modules, and the modules they build on
# at their pinned tags, are read from the workflow that calls the org's
# reusable-ns3-ci.yml (`modules:` and `dependencies:`), so a protocol's
# repository can copy this file unchanged (this copy is swarm-adapter-ns3's,
# swarm-routing/swarm-adapter-ns3#404). A dependency is cloned beside this
# checkout, where the Makefile looks for it too; a checkout already there is
# used as it is, at any revision, unless its origin is another repository.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

workflow=$(grep -l 'uses: .*/reusable-ns3-ci\.yml@' .github/workflows/*.yml | head -n 1)
[ -n "$workflow" ] || { echo "post-create: no workflow calls reusable-ns3-ci.yml" >&2; exit 1; }

# the value of a `key:` in the workflow: one line, or the lines of a `|` block
value() {
  awk -v key="$1:" '
    block && NF { match($0, /^ */); if (RLENGTH <= indent) exit; print $1; next }
    $1 == key && $2 == "|" { match($0, /^ */); indent = RLENGTH; block = 1; next }
    $1 == key { for (i = 2; i <= NF && $i !~ /^#/; i++) print $i; exit }' "$workflow"
}

dirs=() own=() suites=()
for dep in $(value dependencies); do  # name=owner/repo@tag[:subdirectory]
  name=${dep%%=*} spec=${dep#*=}
  repo=${spec%%@*} ref=${spec#*@} sub=.
  case "$ref" in *:*) sub=${ref#*:} ref=${ref%%:*} ;; esac
  dir=$(cd .. && pwd)/${repo##*/}
  if [ -e "$dir" ]; then
    # from the file: git refuses a checkout another user owns; no origin, no objection
    origin=$(git config --file "$dir/.git/config" remote.origin.url 2>/dev/null || true)
    origin=${origin%/} origin=${origin%.git}
    case "${origin,,}" in
      '' | */"${repo,,}" | *:"${repo,,}") ;;
      *)
        echo "post-create: $name is $repo, but the checkout at $dir is of $origin;" \
          "move it, or set its origin to $repo" >&2
        exit 1
        ;;
    esac
    echo ">> $name: using the checkout at $dir as it is (CI builds on $ref)"
  else
    echo ">> $name: cloning $repo $ref into $dir"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$ref" "https://github.com/$repo" "$dir"
  fi
  dirs+=("$name=$dir/$sub")
done
for module in $(value modules); do  # name=directory
  dirs+=("${module%%=*}=$PWD/${module#*=}")
  own+=("${module%%=*}")
  suites+=(--suite "${module%%=*}")
done
[ ${#own[@]} -gt 0 ] || { echo "post-create: no modules: in $workflow" >&2; exit 1; }

# contrib/<name> in the ns-3 tree links to the checkout: an edit there is an
# edit here, and `./ns3 build` compiles only what changed
ns3-build-contrib --strict-warnings --quality-modules "$(IFS=';'; echo "${own[*]}")" \
  "${suites[@]}" "${dirs[@]}"

cat <<EOF

>> Built and tested: ${own[*]}. From here:

     cd ${NS3DIR:-/opt/ns-3}
     ./ns3 build && ./test.py -n -s ${own[0]}     # after an edit
     ./ns3 show targets                           # the programs ./ns3 run takes
EOF
