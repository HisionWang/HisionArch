#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/common.sh"
[[ $# == 0 || ( $# == 1 && $1 == --check ) ]] || die "Usage: $0 [--check]"
require_tool git
relative=hardware/cpu/miniXiangShan
expected=$(git -C "$HISION_ROOT" rev-parse ":$relative")
if [[ ! -e "$CPU_ROOT/.git" ]]; then
  [[ ${1:-} != --check ]] || die "CPU submodule is missing. Run make deps first."
  git -C "$HISION_ROOT" submodule update --init --recursive -- "$relative"
fi
actual=$(git -C "$CPU_ROOT" rev-parse HEAD)
[[ $actual == "$expected" ]] ||
  die "CPU checkout is $actual; the parent pins $expected. See docs/howto/dependencies.md."
# CPU fixes are included in the pinned upstream revision. Preserve local work
# and reject any checkout that differs from that revision.
[[ -z $(git -C "$CPU_ROOT" ls-files --others --exclude-standard) ]] ||
  die "CPU checkout has untracked files; preserve them before preparing the pinned sources."
git -C "$CPU_ROOT" diff --quiet --no-ext-diff --no-textconv -- &&
  git -C "$CPU_ROOT" diff --cached --quiet --no-ext-diff --no-textconv HEAD -- ||
  die "CPU checkout has local changes; preserve them before preparing the pinned sources."
echo "CPU project: miniXiangShan $actual"
