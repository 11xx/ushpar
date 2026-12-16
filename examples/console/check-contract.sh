#!/usr/bin/env bash
set -euo pipefail

bake=$1
source=$2
out=$3

expect_fail() {
    local name=$1 expected_re=$2 mutated=$out/contract-$1.ush err=$out/contract-$1.err
    cat >"$mutated"
    ! cmp -s "$source" "$mutated" || { echo "contract '$name': unchanged" >&2; exit 1; }
    ! "$bake" <"$mutated" >/dev/null 2>"$err" || { echo "contract '$name': unexpectedly succeeded" >&2; exit 1; }
    grep -Eq "$expected_re" "$err" || { echo "contract '$name': bad error:" >&2; cat "$err" >&2; exit 1; }
}

sed 's/^  bind enabled = !input_muted$/  bind enabled = narrow/' "$source" |
    expect_fail enabled-narrow '^Sound desk: 66:[1-9][0-9]* .*enabled'
sed '/^  bind enabled = !output_muted$/d' "$source" |
    expect_fail missing-enabled '^Sound desk: 68:[1-9][0-9]* .*enabled'
sed '61s/^  bind x = title\.inset$/  bind x = input_muted ? 16 : 20/' "$source" |
    expect_fail layout-mute '^Sound desk: 61:[1-9][0-9]* .*x'
sed '65d' "$source" >"$out/contract-optional-tint.ush"
"$bake" <"$out/contract-optional-tint.ush" >/dev/null
