#!/usr/bin/env bash
# skillctl-route.sh - resolve an intent to one skill and print it.
#
#   skillctl-route.sh "build a godot UI with shaders" [limit]
#
# The engine is looked for next to this script first (a bundle install
# puts it in ../bin), then on PATH.  Everything else is the same as
# running `skillctl find` and `skillctl show` by hand.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

cli=""
for cand in "$here/../../bin/skillctl" "$here/../../../bin/skillctl" "$(command -v skillctl 2>/dev/null || true)"; do
    if [ -n "$cand" ] && [ -x "$cand" ]; then
        cli="$cand"
        break
    fi
done

if [ -z "$cli" ]; then
    echo "skillctl-route: the engine is not installed - looked on PATH and next to this script" >&2
    exit 127
fi

intent="${1:-}"
if [ -z "$intent" ]; then
    echo "usage: skillctl-route.sh <intent> [limit]" >&2
    exit 2
fi
limit="${2:-3}"

hits="$("$cli" find --limit "$limit" "$intent" || true)"
if [ -z "$hits" ]; then
    echo "skillctl-route: no skill matched \"$intent\"" >&2
    echo "rephrase with the vocabulary the skill would use (engine, language, artifact)" >&2
    exit 1
fi

# The first line is "name [stored] - description"; the name is the first word.
name="$(printf '%s\n' "$hits" | head -1 | awk '{print $1}')"
if [ -z "$name" ]; then
    echo "skillctl-route: could not read the answer from the engine" >&2
    exit 1
fi

exec "$cli" show "$name"
