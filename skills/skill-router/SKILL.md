---
name: skill-router
description: >-
  Use this skill FIRST, before any other skill, whenever the task could be
  done by a skill on this machine. It is the index of every other skill
  here: it turns one intent into exactly one skill and reads only that
  one, so the whole catalog never has to sit in the context. Load this
  skill first, then route through the engine.
when_to_use: >-
  Any request that might be covered by a skill, and always before
  reading, listing or walking a skills directory yourself.
---

# Skill Router

This skill is the index. Every other skill on this machine is reachable
through it, so the context you pay for is one skill at a time instead of
the whole catalog.

The engine that does the reading is `skillctl`. It is installed next to
this skill or on PATH.

## 1. Rank candidates by intent

   skillctl find "build a godot UI with shaders"
   skillctl find --json --limit 5 "deploy macos app"
   skillctl find --mode bm25 "exact wording I expect in the body"

Modes: auto (default: BM25F over skill bodies plus the metadata
list), bm25, hybrid (adds the dense list), vector. --explain adds
per-list ranks so a wrong hit is diagnosable. Output is one line
per hit, capped at 8 by default.

auto deliberately stays lexical: a dense list only helps when the
encoder actually reads the corpus. Use --mode hybrid after installing
a bilingual model (see README).

## 2. Fetch the winner on demand

   skillctl show <name>            # prints its SKILL.md
   skillctl show <name> --meta     # name/description/path only

Both steps in one call, if the helper script is available:

   scripts/skillctl-route.sh "build a godot UI with shaders"

## Rules

- This skill comes first. Before you answer, decide whether a skill
  covers the task; if you are not sure which one, ask the index rather
  than guessing.
- Find first, then show. Prefer `skillctl find` over walking the skill
  directories yourself: those paths are an implementation detail of the
  store, and bypassing the index is what makes selection irreproducible.
- **The engine is a shortcut, never a gate.** If `skillctl` is missing,
  fails, or returns nothing useful, do not stall and do not conclude
  that no skill exists: every skill is still on disk.
  `SKILLCTL-INDEX.md` at the root of the skills directory maps each name
  to the directory it lives in. Read that and carry on.
- `show` accepts a name, a unique prefix, or a unit id. On a duplicate
  name it prints the candidates with their ids and exits 2; pick one
  id rather than guessing.
- One intent per call. Use --limit to keep output small.
- If nothing matches, rephrase with the domain vocabulary the skill
  itself would use (engine, language, artifact) before concluding that
  no skill exists.
- A stale index is still usable; `skillctl index` refreshes it.
