#!/bin/bash
#
# e2e.sh - end to end test of the skillctl workflow against a throwaway home.
#
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${SKILLCTL_BIN:-$ROOT/build/skillctl}"
WORK="${TMPDIR:-/tmp}/skillctl-e2e-$$"
FIX="$WORK/home"
STORE="$WORK/store"

pass=0
fail=0

ok() { pass=$((pass + 1)); printf '  ok   %s\n' "$1"; }
no() { fail=$((fail + 1)); printf '  FAIL %s\n' "$1"; }

check() { # check <description> <condition-as-shell>
    if eval "$2"; then ok "$1"; else no "$1"; fi
}

cleanup() { rm -rf "$WORK"; }
trap cleanup EXIT

if [ ! -x "$BIN" ]; then
    echo "build the binary first: make"
    exit 1
fi

rm -rf "$WORK"
mkdir -p "$FIX"

# ------------------------------------------------------------- fixture --
mkdir -p "$FIX/.zcode/skills/alpha/references" "$FIX/.zcode/skills/beta"
printf -- '---\nname: alpha\ndescription: The alpha skill\n---\n\nbody\n' \
    > "$FIX/.zcode/skills/alpha/SKILL.md"
echo "reference" > "$FIX/.zcode/skills/alpha/references/note.md"
printf -- '---\nname: beta\ndescription: >\n  The beta skill\n  spanning lines\n---\n' \
    > "$FIX/.zcode/skills/beta/SKILL.md"

mkdir -p "$FIX/.claude/skills/alpha" "$FIX/.claude/skills/gamma"
printf -- '---\nname: alpha\ndescription: A different alpha\n---\n' \
    > "$FIX/.claude/skills/alpha/SKILL.md"
printf -- '---\nname: gamma\ndescription: Gamma\n---\n' \
    > "$FIX/.claude/skills/gamma/SKILL.md"

# a skill nested inside a skill must not count twice
mkdir -p "$FIX/.agents/skills/super/inner"
printf -- '---\nname: super\ndescription: Super skill\n---\n' > "$FIX/.agents/skills/super/SKILL.md"
printf -- '---\nname: inner\ndescription: Inner skill\n---\n' \
    > "$FIX/.agents/skills/super/inner/SKILL.md"

# the plugin cache layout: skills/<group>/<skill>
mkdir -p "$FIX/.zcode/cli/plugins/cache/plug/1.0.0/skills/godot/godot-2d"
printf -- '---\nname: godot-2d\ndescription: 2D in Godot\n---\n' \
    > "$FIX/.zcode/cli/plugins/cache/plug/1.0.0/skills/godot/godot-2d/SKILL.md"

# CRLF line endings and a quoted name
mkdir -p "$FIX/.cursor/skills/crlf"
printf -- '---\r\nname: "quoted-name"\r\ndescription: crlf file\r\n---\r\n' \
    > "$FIX/.cursor/skills/crlf/SKILL.md"

export HOME="$FIX"
export SKILLCTL_HOME="$STORE"

# ---------------------------------------------------------------- scan --
echo "scan"
out=$("$BIN" scan --json)
units=$(echo "$out" | python3 -c 'import json,sys; print(json.load(sys.stdin)["stats"]["units"])')
check "finds 7 skill directories" "[ '$units' = 7 ]"

names=$(echo "$out" | python3 -c '
import json,sys
d=json.load(sys.stdin)
print(" ".join(sorted(u["name"] for u in d["units_detail"])))')
check "names parsed correctly" \
    "[ '$names' = 'alpha alpha beta gamma godot-2d quoted-name super' ]"

roots=$(echo "$out" | python3 -c '
import json,sys
d=json.load(sys.stdin)
print(" ".join(sorted(r["path"] for r in d["skill_roots_detail"])))')
check "nested skill is not a separate unit" \
    "! echo '$roots' | grep -q 'super/inner' "

# -------------------------------------------------------------- import --
echo "import"
out=$("$BIN" import --json)
imported=$(echo "$out" | python3 -c 'import json,sys; print(json.load(sys.stdin)["imported"])')
check "imports every skill" "[ '$imported' = 7 ]"
check "the store holds one directory per skill" "[ \"\$(ls '$STORE/units' | wc -l | tr -d ' ')\" = 7 ]"

# a second import changes nothing
out=$("$BIN" import --json)
present=$(echo "$out" | python3 -c 'import json,sys; print(json.load(sys.stdin)["already_present"])')
check "a second import is a no-op" "[ '$present' = 7 ]"

# ---------------------------------------------------------------- link --
echo "link"
out=$("$BIN" link --json)
links=$(echo "$out" | python3 -c 'import json,sys; print(json.load(sys.stdin)["skills"])')
check "seven unique skills are linked" "[ '$links' = 7 ]"

for agent in zcode agents claude cursor; do
    check "$agent's skills directory is a symlink" "[ -L '$FIX/.$agent/skills' ]"
done

check "the zcode view is reachable through the symlink" \
    "[ -f '$FIX/.zcode/skills/alpha/SKILL.md' ]"
check "the claude view is reachable through the symlink" \
    "[ -f '$FIX/.claude/skills/gamma/SKILL.md' ]"
check "the quoted name survived the frontmatter parser" \
    "[ -f '$FIX/.cursor/skills/quoted-name/SKILL.md' ]"
check "the shared .agents skill reaches every agent" \
    "[ -f '$FIX/.zcode/skills/super/SKILL.md' ] && [ -f '$FIX/.cursor/skills/super/SKILL.md' ]"
check "the plugin cache skill is reachable" \
    "[ -f '$FIX/.zcode/skills/godot-2d/SKILL.md' ]"

# scope "own": each agent keeps its own version of a same named skill
check "each agent keeps its own alpha" \
    "grep -q 'The alpha skill' '$FIX/.zcode/skills/alpha/SKILL.md' && \
     grep -q 'A different alpha' '$FIX/.claude/skills/alpha/SKILL.md'"

check "the original directory was kept in the trash" \
    "[ -d \"\$(echo '$out' | python3 -c 'import json,sys; d=json.load(sys.stdin); print([a[\"backup\"] for a in d[\"agents\"] if a[\"id\"]==\"zcode\"][0])')/skills\" ]"

# scope "all": every agent sees every skill
"$BIN" link --scope all > /dev/null
check "with scope all both alpha variants are kept" \
    "[ -d '$FIX/.claude/skills/alpha' ] && [ -d '$FIX/.claude/skills/alpha__'* ]"
check "with scope all every agent sees the plugin skill" \
    "[ -f '$FIX/.cursor/skills/godot-2d/SKILL.md' ]"
"$BIN" link --scope own > /dev/null

# -------------------------------------------------------------- status --
echo "status"
state=$("$BIN" status --json | python3 -c '
import json,sys
d=json.load(sys.stdin)
print(" ".join(a["state"] for a in d["agents"]))')
check "every agent reports as linked" \
    "[ \"\$state\" = \"linked linked linked linked\" ]"

# -------------------------------------------------------------- unlink --
echo "unlink"
"$BIN" unlink --all > /dev/null
check "the original directory came back" "[ -d '$FIX/.zcode/skills' ] && [ ! -L '$FIX/.zcode/skills' ]"
check "its contents came back too" "[ -f '$FIX/.zcode/skills/alpha/SKILL.md' ]"
check "the claude directory came back" "[ -f '$FIX/.claude/skills/gamma/SKILL.md' ]"
check "the cursor directory came back" "[ -f '$FIX/.cursor/skills/crlf/SKILL.md' ]"

# -------------------------------------------------------------- router --
echo "router"
out=$("$BIN" find alpha)
check "find resolves a name" "echo \"\$out\" | grep -q '^alpha'"
out=$("$BIN" find --json "spanning lines")
check "find ranks a description match" "echo \"\$out\" | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d and d[0][\"name\"]==\"beta\"'"
out=$("$BIN" show gamma)
check "show prints the skill body" "echo \"\$out\" | grep -q 'name: gamma'"
"$BIN" show alpha > /dev/null 2>&1
rc=$?
check "a duplicate name is reported as ambiguous" "[ $rc -eq 2 ]"
out=$("$BIN" show gamma --meta)
check "show --meta prints metadata" "echo \"\$out\" | grep -q '^name: gamma'"
"$BIN" show definitely-not-a-skill > /dev/null 2>&1
rc=$?
check "an unknown name exits nonzero" "[ $rc -ne 0 ]"
"$BIN" router-skill > "$WORK/router.md"
check "router-skill emits a skill" "grep -q 'name: skill-router' '$WORK/router.md'"
"$BIN" router-skill --install > /dev/null
check "router-skill --install lands in the shared root" "[ -f '$FIX/.agents/skills/skill-router/SKILL.md' ]"
check "the embedded skill is the repo file" \
    "diff -q <('$BIN' router-skill) '$ROOT/skills/skill-router/SKILL.md' > /dev/null"
check "the embedded helper is the repo file" \
    "diff -q <('$BIN' router-skill --script) '$ROOT/skills/skill-router/scripts/skillctl-route.sh' > /dev/null"

# ------------------------------------------------------------------ gc --
echo "gc"
out=$("$BIN" gc --json)
removed=$(echo "$out" | python3 -c 'import json,sys; print(json.load(sys.stdin)["removed"])')
check "gc removes the units nothing points at" "[ '$removed' = 7 ]"

# --------------------------------------------------------------- sync --
echo "sync"
mkdir -p "$FIX/.zcode/skills/delta"
printf -- '---\nname: delta\ndescription: Appeared later\n---\n' > "$FIX/.zcode/skills/delta/SKILL.md"
"$BIN" link > /dev/null
check "a newly appeared skill is adopted" "[ -f '$FIX/.zcode/skills/delta/SKILL.md' ]"

# ------------------------------------------------- degradation contract --
echo "degradation"
# A body-only signal, in its own home and store: the term appears nowhere in
# name or description, so only an index that carries the body can find it.
PHOME="$WORK/probe-home"
PSTORE="$WORK/probe-store"
mkdir -p "$PHOME/.zcode/skills/body-signal"
printf -- '---\nname: body-signal\ndescription: a fixture with no giveaway\n---\n\nRun the zymurgy handshake first.\n' \
    > "$PHOME/.zcode/skills/body-signal/SKILL.md"
HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" scan > /dev/null
# import is what writes the catalog; index reads it.
HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" import > /dev/null
HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" index > /dev/null

out=$(HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" find "zymurgy handshake")
check "find reaches a term that only lives in the body" "echo \"\$out\" | grep -q 'body-signal'"
out=$(HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" find --mode bm25 --limit 2 "zymurgy")
check "--mode bm25 answers without vectors" "echo \"\$out\" | grep -q 'body-signal'"
out=$(HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" find --mode hybrid --limit 2 "zymurgy")
check "--mode hybrid degrades to lexical instead of failing" "echo \"\$out\" | grep -q 'body-signal'"
HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" find --mode vector "zymurgy" > /dev/null 2>&1
rc=$?
check "--mode vector says why it cannot run" "[ $rc -ne 0 ]"

# embed with no model must explain itself, not crash.
HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" embed > "$WORK/embed.log" 2>&1
rc=$?
check "embed without a model exits nonzero" "[ $rc -ne 0 ]"
check "embed explains what it expected" "grep -q 'model_qint8.onnx\|SKILLCTL_EMBEDDER\|SKILLCTL_GGUF_MODEL' '$WORK/embed.log'"

# The reranker is opt-in and must not change a clean answer.
out=$(HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" find --rerank --limit 2 "zymurgy")
check "--rerank runs without breaking the answer" "echo \"\$out\" | grep -q 'body-signal'"

# doctor reports the vector path honestly.
out=$(HOME="$PHOME" SKILLCTL_HOME="$PSTORE" "$BIN" doctor --json)
check "doctor reports a vector backend field" "echo \"\$out\" | grep -q 'vector_backend'"
check "doctor reports vectors_match_encoder" "echo \"\$out\" | grep -q 'vectors_match_encoder'"

# ----------------------------------------------------------- agent-first --
# The router has to become the agent's first move: the skill itself, the
# rule in the instruction file, and a hook that puts the rule in front of
# the model on every prompt.
echo "agent-first"
AFHOME="$WORK/af-home"
AFSTORE="$WORK/af-store"
mkdir -p "$AFHOME/.zcode/skills/alpha" "$AFHOME/.zcode/cli" "$AFHOME/.claude/skills/gamma"
printf -- '---\nname: alpha\ndescription: The alpha skill\n---\n\nbody\n' \
    > "$AFHOME/.zcode/skills/alpha/SKILL.md"
printf -- '---\nname: gamma\ndescription: The gamma skill\n---\n\nbody\n' \
    > "$AFHOME/.claude/skills/gamma/SKILL.md"
printf '{\n  "skills": { "enabled": true }\n}\n' > "$AFHOME/.zcode/cli/config.json"
printf '{\n  "model": "opus"\n}\n' > "$AFHOME/.claude/settings.json"

out=$(HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --json)
check "the agent root becomes a link to the view" \
    "[ -L '$AFHOME/.zcode/skills' ]"
check "the view holds exactly one skill" \
    "[ \"\$(find '$AFSTORE/views/zcode' -maxdepth 1 -type l | wc -l | tr -d ' ')\" = 1 ]"
check "the one skill is the router" \
    "[ -f '$AFHOME/.zcode/skills/skill-router/SKILL.md' ]"
check "the rule lands in the instruction file" \
    "grep -q 'skillctl:agent-first:begin' '$AFHOME/.zcode/AGENTS.md'"
check "the rule names the engine" \
    "grep -q 'skillctl find' '$AFHOME/.zcode/AGENTS.md'"
check "the hook is registered" \
    "grep -q 'UserPromptSubmit' '$AFHOME/.zcode/cli/config.json'"
check "the settings file keeps what it had" \
    "grep -q '\"enabled\": true' '$AFHOME/.zcode/cli/config.json'"
check "the claude agent gets its own hook shape" \
    "grep -q 'UserPromptSubmit' '$AFHOME/.claude/settings.json'"
check "the claude settings keep their model" \
    "grep -q 'opus' '$AFHOME/.claude/settings.json'"

# Running it again must not pile up hooks.
HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first > /dev/null
count=$(python3 -c '
import json,sys
d=json.load(open(sys.argv[1]))
print(len(d["hooks"]["events"]["UserPromptSubmit"]))' "$AFHOME/.zcode/cli/config.json")
check "a second run does not duplicate the hook" "[ '$count' = 1 ]"

# The hook has to answer in the shape an agent expects.
out=$(HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --hook)
check "the hook payload names its event" \
    "echo \"\$out\" | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d[\"hookSpecificOutput\"][\"hookEventName\"]==\"UserPromptSubmit\"'"
check "the hook payload carries the rule" \
    "echo \"\$out\" | python3 -c 'import json,sys; d=json.load(sys.stdin); assert \"skill-router\" in d[\"hookSpecificOutput\"][\"additionalContext\"]'"

# The engine must never be a dead end: the view carries a plain index of
# every skill the agent would have seen, and its paths work without us.
check "the view carries a fallback index" \
    "[ -f '$AFHOME/.zcode/skills/SKILLCTL-INDEX.md' ]"
check "the fallback index names a skill" \
    "grep -q '| alpha |' '$AFHOME/.zcode/skills/SKILLCTL-INDEX.md'"
fallback_path=$(grep '| alpha |' "$AFHOME/.zcode/skills/SKILLCTL-INDEX.md" | awk -F'|' '{print $3}' | tr -d ' ')
check "a fallback path is readable on its own" "[ -f '$fallback_path/SKILL.md' ]"
check "the fallback index says nothing is deleted" \
    "grep -q 'Nothing is ever deleted' '$AFHOME/.zcode/skills/SKILLCTL-INDEX.md'"

# The router has to be able to reach the skills it replaced.
out=$(HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" find alpha)
check "the router still reaches the skills behind it" "echo \"\$out\" | grep -q '^alpha'"

# A hook exits 2 to block; ours must never do that.
printf '{"hook_event_name":"UserPromptSubmit","prompt":"do something long enough to route"}' | \
    HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --hook > /dev/null
rc=$?
check "the hook never blocks a prompt" "[ $rc -eq 0 ]"

# The hook must not talk over a continuation or an explicit command.
out=$(printf '{"hook_event_name":"UserPromptSubmit","prompt":"\u7ee7\u7eed"}' | \
      HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --hook)
check "the hook stays quiet on a continuation" "[ -z \"\$out\" ]"
out=$(printf '{"hook_event_name":"UserPromptSubmit","prompt":"/clear"}' | \
      HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --hook)
check "the hook stays quiet on a slash command" "[ -z \"\$out\" ]"
out=$(printf '{"hook_event_name":"UserPromptSubmit","prompt":"skillctl find godot ui"}' | \
      HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --hook)
check "the hook stays quiet when the agent is already routing" "[ -z \"\$out\" ]"

# Advisory leaves the agent's own skills alone and only changes the rule.
# It runs in its own home, because the root above is already a link.
ADHOME="$WORK/af-advisory"
mkdir -p "$ADHOME/.zcode/skills/alpha"
printf -- '---\nname: alpha\ndescription: The alpha skill\n---\n\nbody\n' \
    > "$ADHOME/.zcode/skills/alpha/SKILL.md"
HOME="$ADHOME" SKILLCTL_HOME="$WORK/af-advisory-store" "$BIN" agent-first --policy advisory > /dev/null
check "advisory keeps the skills root" \
    "[ -d '$ADHOME/.zcode/skills' ] && [ ! -L '$ADHOME/.zcode/skills' ]"
check "advisory still writes the rule" \
    "grep -q 'skillctl:agent-first:begin' '$ADHOME/.zcode/AGENTS.md'"
check "advisory still registers the hook" \
    "grep -q 'UserPromptSubmit' '$ADHOME/.zcode/cli/config.json'"

# Taking it back out leaves the user's own settings alone.
HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" agent-first --remove > /dev/null
check "the rule is gone from the instruction file" \
    "! grep -q 'skillctl:agent-first:begin' '$AFHOME/.zcode/AGENTS.md'"
check "the hook is gone from the settings" \
    "! grep -q 'UserPromptSubmit' '$AFHOME/.zcode/cli/config.json'"
check "the settings file keeps what it had" \
    "grep -q '\"enabled\": true' '$AFHOME/.zcode/cli/config.json'"
check "the claude settings keep their model" \
    "grep -q 'opus' '$AFHOME/.claude/settings.json'"

# The full view comes back with a plain link.
HOME="$AFHOME" SKILLCTL_HOME="$AFSTORE" "$BIN" link > /dev/null
check "link gives the agent its skills back" \
    "[ -f '$AFHOME/.zcode/skills/alpha/SKILL.md' ]"

echo
printf '%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
