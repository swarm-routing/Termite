#!/usr/bin/env bash
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# Dev container post-create (#146): build this repository's ns-3 module on the
# image's warm ns-3 tree and run its suite, as CI does.
#
# Nothing here names a repository: the modules, and the modules they build on
# at their pinned tags, are read from the workflow that calls the org's
# reusable-ns3-ci.yml (`modules:` and `dependencies:`), so any protocol's
# repository can use this file (it came from swarm-adapter-ns3,
# swarm-routing/swarm-adapter-ns3#404). A dependency is cloned beside this
# checkout, where the Makefile looks for it too; a checkout already there is
# used as it is, at any revision, unless its origin is another repository.
set -euo pipefail
unset GIT_DIR GIT_WORK_TREE  # set by a git hook, they would redirect every git call below
cd "$(dirname "${BASH_SOURCE[0]}")/.."

workflow=$(grep -l 'uses: .*/reusable-ns3-ci\.yml@' .github/workflows/*.yml | head -n 1)
[ -n "$workflow" ] || { echo "post-create: no workflow calls reusable-ns3-ci.yml" >&2; exit 1; }

# the value of a `key:` in the workflow: one line, or the lines of a `|`, `|-` or `|+` block
value() {
  awk -v key="$1:" '
    block && NF { match($0, /^ */); if (RLENGTH <= indent) exit; print $1; next }
    $1 == key && $2 ~ /^[|][-+]?$/ { match($0, /^ */); indent = RLENGTH; block = 1; next }
    $1 == key { for (i = 2; i <= NF && $i !~ /^#/; i++) print $i; exit }' "$workflow"
}

dirs=() own=() suites=() notes=()
for dep in $(value dependencies); do  # name=owner/repo@tag[:subdirectory]
  name=${dep%%=*} spec=${dep#*=}
  repo=${spec%%@*} ref=${spec#*@} sub=.
  case "$ref" in *:*) sub=${ref#*:} ref=${ref%%:*} ;; esac
  dir=$(cd .. && pwd)/${repo##*/}
  if [ -e "$dir" ]; then
    # no repository or no origin (exit 1): no objection. safe.directory: git else
    # refuses a checkout another user owns
    origin=
    if [ -e "$dir/.git" ]; then
      origin=$(git -c safe.directory='*' -C "$dir" config --get remote.origin.url) || [ $? -eq 1 ] || {
        echo "post-create: git cannot read the checkout at $dir (above); move it or repair it" >&2
        exit 1
      }
    fi
    origin=${origin%/} origin=${origin%.git}
    case "${origin,,}" in  # any host: an ssh alias or a mirror is the same repository
      '' | */"${repo,,}" | *:"${repo,,}") ;;
      *)
        # the origin itself is not printed: an https one can hold a token
        echo "post-create: $name is $repo, but the checkout at $dir has another origin;" \
          "move it, or set its origin to $repo" >&2
        exit 1
        ;;
    esac
    echo ">> $name: using the checkout at $dir as it is (CI builds on $ref)"
    # as the Makefile: say so when the build is not the one CI makes
    if ! { [ -e "$dir/.git" ] &&
      git -c safe.directory='*' -C "$dir" tag --points-at HEAD | grep -qxF -- "$ref"; }; then
      notes+=("post-create: $dir is not at $ref ($workflow's tag): built on it as it is")
    fi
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
# last, so the build's output does not bury it
[ ${#notes[@]} -eq 0 ] || printf '%s\n' "" "${notes[@]}" >&2
