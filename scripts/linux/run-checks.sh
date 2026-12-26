#!/bin/sh
# Runs the tree check and the host unit tests on a copy of the source mounted
# at /src, both at once, and prints each one's output in turn. The copy keeps
# the mounted tree unchanged. Exit status 0 only when both pass.
#
# V9X_BUILD_ID names the build in the test program (default: linux-local).
set -eu

src=${V9X_SOURCE:-/src}
work=${V9X_WORK:-/work}
build_id=${V9X_BUILD_ID:-linux-local}

[ -f "$src/scripts/check-tree.ps1" ] || {
    echo "No Velocity9x tree at $src. Mount one there read-only." >&2
    exit 2
}

# Not needed by either check, and large. Of docs/probe, check-tree reads only
# the survey reports in references.
tar -C "$src" --exclude=./.git --exclude=./.claude --exclude=./build --exclude=./tmp \
    --exclude=./releases --exclude=./docs/probe -cf "$work/tree.tar" .
tar -C "$src" -rf "$work/tree.tar" ./docs/probe/references
mkdir -p "$work/tree"
tar -C "$work/tree" -xf "$work/tree.tar"
rm -f "$work/tree.tar"
cd "$work/tree"

pwsh -NoProfile -File scripts/check-tree.ps1 >"$work/tree.log" 2>&1 &
tree_pid=$!
pwsh -NoProfile -File scripts/build-host.ps1 -BuildId "$build_id" >"$work/host.log" 2>&1 &
host_pid=$!

tree_status=0
wait "$tree_pid" || tree_status=$?
host_status=0
wait "$host_pid" || host_status=$?

echo "==> check-tree"
cat "$work/tree.log"
echo "==> host tests"
cat "$work/host.log"
echo "check-tree exit $tree_status, host tests exit $host_status"

[ "$tree_status" -eq 0 ] && [ "$host_status" -eq 0 ]
