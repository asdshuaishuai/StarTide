#!/usr/bin/env bash
#
# package.sh - build the distribution bundle.
#
# A bundle holds the engine and the skill that teaches an agent to use it,
# bound together:
#
#   skillctl-<os>-<arch>/
#     bin/skillctl            the engine
#     skills/skill-router/    the skill agents load
#       SKILL.md
#       scripts/skillctl-route.sh
#     install.sh              the classic installer
#     install.ps1             the same, for Windows
#     README.md
#
# The skill's helper script looks for the engine at ../../bin/skillctl,
# which is exactly where the bundle keeps it, so the two cannot come
# apart.
#
#   scripts/package.sh                 build for this machine
#   scripts/package.sh --out /tmp/dist where to put the bundle
#   scripts/package.sh --name X        call the archive something else
#   SKILLCTL_BIN=... scripts/package.sh  use an already built engine
#
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${VERSION:-0.1.0}"
OUT="${OUT:-$ROOT/dist}"

os="$(uname -s | tr '[:upper:]' '[:lower:]')"
case "$os" in
    darwin) os="macos" ;;
    linux) os="linux" ;;
    mingw*|msys*|cygwin*) os="windows" ;;
esac
arch="$(uname -m)"
case "$arch" in
    x86_64|amd64) arch="x64" ;;
    arm64|aarch64) arch="arm64" ;;
esac

NAME=""
while [ $# -gt 0 ]; do
    case "$1" in
        --out) OUT="$2"; shift 2 ;;
        --version) VERSION="$2"; shift 2 ;;
        --name) NAME="$2"; shift 2 ;;
        -h|--help)
            sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "package.sh: unknown option '$1'" >&2; exit 2 ;;
    esac
done

VERSION="${VERSION#v}"
[ -n "$NAME" ] || NAME="skillctl-$VERSION-$os-$arch"
STAGE="$OUT/$NAME"

# ------------------------------------------------------------- the engine --
if [ -n "${SKILLCTL_BIN:-}" ]; then
    BIN="$SKILLCTL_BIN"
elif [ -x "$ROOT/build/skillctl" ]; then
    BIN="$ROOT/build/skillctl"
else
    echo "building the engine..."
    (cd "$ROOT" && make build/skillctl VERSION="$VERSION" >&2)
    BIN="$ROOT/build/skillctl"
fi
[ -x "$BIN" ] || { echo "package.sh: no engine at $BIN" >&2; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE/bin" "$STAGE/skills"

if [ "$os" = "windows" ]; then
    cp "$BIN" "$STAGE/bin/skillctl.exe"
else
    cp "$BIN" "$STAGE/bin/skillctl"
    chmod 755 "$STAGE/bin/skillctl"
fi

# ------------------------------------------------------------- the skill --
mkdir -p "$STAGE/skills/skill-router/scripts"
cp "$ROOT/skills/skill-router/SKILL.md" "$STAGE/skills/skill-router/SKILL.md"
cp "$ROOT/skills/skill-router/scripts/skillctl-route.sh" \
   "$STAGE/skills/skill-router/scripts/skillctl-route.sh"
chmod 755 "$STAGE/skills/skill-router/scripts/skillctl-route.sh"

cp "$ROOT/scripts/install.sh" "$STAGE/install.sh"
chmod 755 "$STAGE/install.sh"
cp "$ROOT/scripts/install.ps1" "$STAGE/install.ps1"
# The bundle README is the install page without its site front matter.
awk 'NR==1 && $0=="---" {fm=1; next} fm && $0=="---" {fm=0; next} !fm {print}' \
    "$ROOT/docs/INSTALL.md" > "$STAGE/README.md"

# -------------------------------------------------------------- the seal --
if command -v sha256sum > /dev/null 2>&1; then
    (cd "$OUT" && find "$NAME" -type f -print0 | sort -z | xargs -0 sha256sum > "$NAME.sha256")
else
    (cd "$OUT" && find "$NAME" -type f -print0 | sort -z | xargs -0 shasum -a 256 > "$NAME.sha256")
fi

# ------------------------------------------------------------- the bundle --
if [ "$os" = "windows" ]; then
    python3 -c "import shutil,sys; shutil.make_archive(sys.argv[1], 'zip', sys.argv[2], sys.argv[3])" \
        "$OUT/$NAME" "$OUT" "$NAME"
    echo "$OUT/$NAME.zip"
else
    (cd "$OUT" && tar -czf "$NAME.tar.gz" "$NAME")
    echo "$OUT/$NAME.tar.gz"
fi
