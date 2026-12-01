#!/usr/bin/env bash
#
# install.sh - install the engine and the skill that teaches agents to use
# it, bound together.
#
# The classic way: drop the skill where the agent looks for skills, and
# leave the engine next to it.  On top of that this installer asks the
# engine to make the skill the agent's *first* move, so an agent that
# meets StarTide routes through it instead of guessing.
#
#   ./install.sh                     install the engine and wire the agents up
#   ./install.sh --prefix DIR        put the engine in DIR/bin
#   ./install.sh --no-agent          install only; leave the agents alone
#   ./install.sh --uninstall         take it back out
#   ./install.sh --help
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"
WIRE_AGENTS=1
UNINSTALL=0

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) PREFIX="$2"; shift 2 ;;
        --no-agent) WIRE_AGENTS=0; shift ;;
        --uninstall) UNINSTALL=1; shift ;;
        -h|--help)
            sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "install.sh: unknown option '$1'" >&2; exit 2 ;;
    esac
done

BIN="$HERE/bin/skillctl"
[ -x "$BIN" ] || { echo "install.sh: no engine at $BIN" >&2; exit 1; }

# The shared, cross agent skills directory.  The engine takes it from here
# and puts it in front of every agent it knows.
SHARED="$HOME/.agents/skills"
SKILL_DIR="$SHARED/skill-router"

say() { printf '%s\n' "$*"; }

# ------------------------------------------------------------- uninstall --
if [ "$UNINSTALL" = 1 ]; then
    if [ -x "$BIN" ]; then
        say "taking the routing rule back out..."
        "$BIN" agent-first --remove >/dev/null 2>&1 || true
    fi
    if [ -d "$SKILL_DIR" ]; then
        rm -rf "$SKILL_DIR"
        say "removed $SKILL_DIR"
    fi
    rm -f "$PREFIX/bin/skillctl"
    say "removed $PREFIX/bin/skillctl"
    say "run 'skillctl link' to give the agents their full skills view back"
    exit 0
fi

# --------------------------------------------------------------- install --
mkdir -p "$PREFIX/bin"
cp "$BIN" "$PREFIX/bin/skillctl"
chmod 755 "$PREFIX/bin/skillctl"
say "installed $PREFIX/bin/skillctl"

mkdir -p "$SHARED"
rm -rf "$SKILL_DIR"
mkdir -p "$SKILL_DIR/scripts"
cp "$HERE/skills/skill-router/SKILL.md" "$SKILL_DIR/SKILL.md"
cp "$HERE/skills/skill-router/scripts/skillctl-route.sh" "$SKILL_DIR/scripts/skillctl-route.sh"
chmod 755 "$SKILL_DIR/scripts/skillctl-route.sh"
say "installed $SKILL_DIR"

case ":$PATH:" in
    *":$PREFIX/bin:"*) ;;
    *) say ""
       say "note: $PREFIX/bin is not on your PATH."
       say "      add this to your shell profile:"
       say "        export PATH=\"$PREFIX/bin:\$PATH\"" ;;
esac

if [ "$WIRE_AGENTS" = 0 ]; then
    say ""
    say "the agents were left alone. Run 'skillctl agent-first' when you want"
    say "the router to be their first move."
    exit 0
fi

# ------------------------------------------------------------- the wiring --
say ""
say "making the router the agents' first move..."
"$PREFIX/bin/skillctl" agent-first
