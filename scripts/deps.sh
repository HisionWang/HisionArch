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
patch_file="$HISION_ROOT/hardware/cpu/patches/0001-fix-uncached-store-strobe.patch"
[[ -f $patch_file ]] || die "Missing CPU compatibility patch: $patch_file"
# Accept exactly the reviewed patch, never arbitrary local CPU edits. Comparing
# the complete HEAD diff also catches edits outside the patch's hunks/files.
[[ -z $(git -C "$CPU_ROOT" ls-files --others --exclude-standard) ]] ||
  die "CPU checkout has untracked files; preserve them before preparing the pinned sources."
expected_diff=$(<"$patch_file")
actual_diff=$(git -C "$CPU_ROOT" diff --no-ext-diff --no-textconv --no-renames --no-color --full-index --src-prefix=a/ --dst-prefix=b/ --unified=3 HEAD --)
if [[ $actual_diff != "$expected_diff" ]]; then
  [[ -z $actual_diff ]] ||
    die "CPU checkout differs from the pinned revision plus the reviewed store-strobe patch; existing files were preserved."
  [[ ${1:-} != --check ]] || die "CPU store-strobe patch is not applied. Run make deps first."
  git -C "$CPU_ROOT" apply --check "$patch_file"
  git -C "$CPU_ROOT" apply "$patch_file"
fi
echo "CPU project: miniXiangShan $actual"
echo "CPU patch: 0001-fix-uncached-store-strobe.patch"
