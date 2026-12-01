/*
 * cmd_agentfirst.c - "agent-first": make the router the agent's first move.
 *
 * StarTide is reached by other agents through a skill.  This command is
 * what makes that skill the agent's *first* move instead of one more
 * skill in a long list, and it does so in three layers, because no agent
 * offers a single knob for it:
 *
 *   1. the skill      - the router is the only entry in the agent's own
 *                       skills root, so every skill decision has to go
 *                       through the engine.  The other skills stay in the
 *                       store and are reached with "skillctl show".
 *
 *   2. the instruction- the routing rule is written into the agent's
 *                       instruction file (AGENTS.md and friends), so the
 *                       model knows the rule before it picks anything.
 *
 *   3. the hook      - a UserPromptSubmit hook puts the rule in front of
 *                       the model on every single prompt, so the rule is
 *                       re-asserted instead of remembered.
 *
 * The layers are independent; --level chooses how many of them to use.
 * Everything is reversible: "skillctl agent-first --remove" takes the
 * instruction and the hook back out, and "skillctl link" restores the
 * full view.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "router_skill.h"
#include "sh_hash.h"
#include "sh_json.h"

/* The markers around the block we manage inside an instruction file. */
#define AF_BEGIN "<!-- skillctl:agent-first:begin -->"
#define AF_END   "<!-- skillctl:agent-first:end -->"

/*
 * The rule itself.  The hook version is short because it is injected
 * into every single turn; the instruction version may say a little more.
 */
static const char ROUTING_RULE[] =
    "If a skill on this machine could cover the task, load the `skill-router` "
    "skill and let the engine choose. Prefer `skillctl find` over walking a "
    "skills directory yourself: it is the index, and opening a SKILL.md "
    "directly bypasses it. A task that needs no skill needs no routing; skip "
    "it. If `skillctl` is missing or returns nothing, do not stall: read "
    "SKILLCTL-INDEX.md at the root of the skills directory and use it.";

static const char INSTRUCTION_BLOCK[] =
    AF_BEGIN "\n"
    "## Route skills through skillctl first\n"
    "\n"
    "If a skill on this machine could cover the task, load the `skill-router`\n"
    "skill and let the engine choose the one to use:\n"
    "\n"
    "    skillctl find \"<what you are about to do>\"\n"
    "    skillctl show <name>\n"
    "\n"
    "Prefer `skillctl find` over walking a skills directory yourself: it is the\n"
    "index, and opening a SKILL.md directly bypasses it.\n"
    "\n"
    "`skillctl` is a shortcut, never a gate. If it is missing, fails, or\n"
    "returns nothing, do not stall: every skill is still on disk, and\n"
    "`SKILLCTL-INDEX.md` at the root of the skills directory maps each name to\n"
    "its directory.\n"
    AF_END "\n";

/* ------------------------------------------------------------ the skill */

/*
 * Write the embedded router skill into a scratch directory and return
 * its path.  The caller frees it.
 */
static char *materialize_router(const char *home) {
    char *tmp = sh_path_join(home, "tmp");
    char *root = sh_path_join(tmp, "router");
    char *dir = sh_path_join(root, ROUTER_SKILL_NAME);
    char *scripts = sh_path_join(dir, "scripts");
    char *md = sh_path_join(dir, "SKILL.md");
    char *script = sh_path_join(scripts, "skillctl-route.sh");

    if (sh_mkdir_p(scripts) != SH_FS_OK) {
        free(tmp); free(root); free(dir); free(scripts); free(md); free(script);
        return NULL;
    }
    sh_write_file(md, ROUTER_SKILL_MD, strlen(ROUTER_SKILL_MD));
    sh_write_file(script, ROUTER_SCRIPT_SH, strlen(ROUTER_SCRIPT_SH));

    free(tmp);
    free(root);
    free(scripts);
    free(md);
    free(script);
    return dir;
}

/*
 * Put the router into the store and record it in the catalog.  The unit
 * is content addressed, so a second run finds it already there.
 */
static char *store_router(const char *home, int *imported) {
    char *dir = materialize_router(home);
    char hash[65];
    uint64_t size = 0;
    size_t files = 0;
    char *stored = NULL;

    if (!dir) return NULL;
    if (sh_sha256_tree(dir, hash, &size, &files) != SH_FS_OK) {
        free(dir);
        return NULL;
    }

    if (!sh_store_has_unit(home, hash)) {
        if (!cli_dry_run) {
            if (sh_store_import(home, dir, hash, &stored) != SH_FS_OK) {
                free(dir);
                free(stored);
                return NULL;
            }
            if (imported) (*imported)++;
        }
    }

    if (cli_dry_run) {
        /* A rehearsal leaves nothing behind, not even a scratch copy. */
        char *scratch = sh_path_join(home, "tmp");
        if (scratch) {
            sh_remove_tree(scratch);
            free(scratch);
        }
    }

    free(dir);
    free(stored);
    return strdup(hash);
}

/* Record the router in the catalog so "catalog" and the index see it. */
static void catalog_router(const char *home, const char *hash) {
    char *catalog_path = sh_store_catalog_path(home);
    sh_catalog cat;
    sh_catalog_load(&cat, catalog_path);

    sh_catalog_entry *e = sh_catalog_upsert(&cat, hash);
    if (e) {
        if (e->name) free(e->name);
        e->name = strdup(ROUTER_SKILL_NAME);
        if (e->description) free(e->description);
        e->description = strdup(ROUTER_SKILL_DESCRIPTION);
        e->in_store = 1;
        e->size = 0;
        e->file_count = 2;
    }
    if (!cli_dry_run) sh_catalog_save(&cat, catalog_path);
    free(catalog_path);
    sh_catalog_free(&cat);
}

/*
 * Give the agent a skills root that holds exactly one entry: the router.
 * The agent's original directory is moved to the trash, never deleted.
 */
static int link_agent_router(const sh_agent *agent, const char *hash, char **out_trash,
                             char **out_backup) {
    sh_link_entry entry;
    entry.name = (char *)ROUTER_SKILL_NAME;
    entry.id = (char *)hash;

    char *view = sh_store_view_dir(cli_store_home(), agent->id);
    char *trash = NULL;

    sh_fs_status st = sh_view_sync(cli_store_home(), agent->id, &entry, 1, 1, cli_dry_run, &trash);
    if (st != SH_FS_OK) {
        cli_error("%s: could not build the view (%s)", agent->id, sh_fs_strerror(st));
        free(view);
        free(trash);
        return 0;
    }

    st = sh_link_root(agent->root, view, cli_store_home(), agent->id, cli_dry_run, out_backup);
    if (st != SH_FS_OK) {
        if (st == SH_FS_EXISTS)
            cli_error("%s: %s already points somewhere else, leaving it alone", agent->id,
                      agent->root);
        else
            cli_error("%s: could not replace the skills directory (%s)", agent->id,
                      sh_fs_strerror(st));
        free(view);
        free(trash);
        return 0;
    }

    if (out_trash) *out_trash = trash;
    else free(trash);
    free(view);
    return 1;
}

/*
 * The engine must never be a dead end.  Before the view takes over, write a
 * plain index next to it that maps every skill name to its directory, so if
 * skillctl is missing or broken the agent - or the person looking over its
 * shoulder - can still find everything on disk.  A regular file in the view
 * is left alone by sh_view_sync, and the loader ignores it: only
 * directories holding a SKILL.md are skills.
 */
static void write_fallback_index(const char *home, const sh_agent *agent,
                                 const cli_link_list *links) {
    if (cli_dry_run || links->count == 0) return;

    char *view = sh_store_view_dir(home, agent->id);
    char *path = sh_path_join(view, "SKILLCTL-INDEX.md");
    free(view);
    if (!path) return;

    sh_jbuf b;
    sh_jbuf_init(&b);
    sh_jbuf_puts(&b, "# Skill index\n\n");
    sh_jbuf_puts(&b, "Every skill on this machine, mapped to the directory it lives in.\n");
    sh_jbuf_puts(&b, "`skillctl` is the fast way to search this; this file is the way that\n");
    sh_jbuf_puts(&b, "does not depend on it.\n\n");
    sh_jbuf_puts(&b, "| skill | directory |\n|---|---|\n");

    for (size_t i = 0; i < links->count; i++) {
        char *dir = sh_path_join(home, "units");
        char *unit = sh_path_join(dir, links->items[i].id);
        free(dir);
        if (!unit) continue;
        sh_jbuf_puts(&b, "| ");
        sh_jbuf_puts(&b, links->items[i].name);
        sh_jbuf_puts(&b, " | ");
        sh_jbuf_puts(&b, unit);
        sh_jbuf_puts(&b, " |\n");
        free(unit);
    }

    char tail[512];
    snprintf(tail, sizeof(tail),
             "\n%zu skills. Regenerate with `skillctl agent-first`.\n\n"
             "If a directory above is missing, the originals of this agent's own\n"
             "skills directory were moved to `%s/trash/` when the view took over.\n"
             "Nothing is ever deleted.\n",
             links->count, home);
    sh_jbuf_puts(&b, tail);

    sh_write_file(path, b.data, b.len);
    sh_jbuf_free(&b);
    free(path);
}

/* --------------------------------------------------- the instruction file */

/*
 * Insert, replace or remove the managed block in an instruction file.
 * Everything the user wrote around the block is kept.
 */
static const char *edit_instructions(const char *path, int remove) {
    char *text = NULL;
    size_t len = 0;
    if (sh_read_file(path, &text, &len) != SH_FS_OK) {
        if (remove) return "removed"; /* nothing there, nothing to do */
        text = NULL;
        len = 0;
    }

    char *begin = strstr(text ? text : "", AF_BEGIN);
    char *end = begin ? strstr(begin, AF_END) : NULL;

    char *out = NULL;
    size_t out_len = 0;

    if (begin && end) {
        /* Replace or cut out the block, keeping the rest byte for byte. */
        size_t head = (size_t)(begin - text);
        size_t tail_at = (size_t)(end - text) + strlen(AF_END);
        while (tail_at < len && text[tail_at] == '\n') tail_at++;

        out_len = head + (remove ? 0 : strlen(INSTRUCTION_BLOCK)) + (len - tail_at);
        out = malloc(out_len + 1);
        if (!out) { free(text); return "failed"; }
        memcpy(out, text, head);
        if (!remove) memcpy(out + head, INSTRUCTION_BLOCK, strlen(INSTRUCTION_BLOCK));
        memcpy(out + head + (remove ? 0 : strlen(INSTRUCTION_BLOCK)), text + tail_at,
               len - tail_at);
        out[out_len] = '\0';
    } else if (remove) {
        free(text);
        return "removed";
    } else {
        /* Append the block, separated by a blank line. */
        size_t head = len;
        int need_gap = (head > 0 && text[head - 1] != '\n');
        out_len = head + (need_gap ? 1 : 0) + 1 + strlen(INSTRUCTION_BLOCK);
        out = malloc(out_len + 1);
        if (!out) { free(text); return "failed"; }
        memcpy(out, text, head);
        size_t at = head;
        if (need_gap) out[at++] = '\n';
        out[at++] = '\n';
        memcpy(out + at, INSTRUCTION_BLOCK, strlen(INSTRUCTION_BLOCK));
        at += strlen(INSTRUCTION_BLOCK);
        out[at] = '\0';
        out_len = at;
    }

    free(text);

    /* Nothing but whitespace is left: an empty instruction file is
     * cleaner than one holding a stray blank line. */
    if (remove) {
        int blank = 1;
        for (size_t i = 0; i < out_len; i++) {
            if (out[i] != ' ' && out[i] != '\n' && out[i] != '\t' && out[i] != '\r') {
                blank = 0;
                break;
            }
        }
        if (blank) {
            free(out);
            out = strdup("");
            out_len = 0;
        }
    }

    if (cli_dry_run) { free(out); return remove ? "removed" : "written"; }

    char *parent = sh_path_parent(path);
    if (parent) {
        sh_mkdir_p(parent);
        free(parent);
    }
    sh_fs_status st = sh_write_file(path, out, out_len);
    free(out);
    return st == SH_FS_OK ? (remove ? "removed" : "written") : "failed";
}

/* ---------------------------------------------------------- the hook */

/*
 * True when a hook entry is the one we manage.  The engine is called as
 * "<binary> agent-first --hook", so the marker is the argument list; a
 * command style hook carries the same words in the command itself.
 */
static int is_our_hook(const sh_json *entry) {
    const sh_json *hooks = sh_json_obj_get(entry, "hooks");
    size_t n = sh_json_arr_len(hooks);
    for (size_t i = 0; i < n; i++) {
        const sh_json *h = sh_json_arr_get(hooks, i);

        const sh_json *args = sh_json_obj_get(h, "args");
        size_t m = sh_json_arr_len(args);
        for (size_t k = 0; k < m; k++) {
            const char *a = sh_json_as_str(sh_json_arr_get(args, k));
            if (a && strcmp(a, "agent-first") == 0) return 1;
        }

        const char *command = sh_json_obj_str(h, "command");
        if (command && strstr(command, "agent-first") && strstr(command, "--hook")) return 1;
    }
    return 0;
}

/*
 * Drop our hook from an array of hook groups, keeping every other one.
 * Returns the number of entries removed.
 */
static int strip_our_hook(sh_json *groups) {
    int removed = 0;
    for (size_t i = 0; i < sh_json_arr_len(groups);) {
        const sh_json *g = sh_json_arr_get(groups, i);
        if (g && is_our_hook(g)) {
            sh_json_arr_remove(groups, i);
            removed++;
            continue;
        }
        i++;
    }
    return removed;
}

/*
 * Register (or remove) the UserPromptSubmit hook in an agent's settings
 * file.  The shape of the file differs per agent, so the style comes from
 * the configuration.
 */
static const char *edit_hook(const sh_agent *agent, int remove) {
    if (!agent->hooks_config || agent->hook_style == SH_HOOK_NONE) return "unsupported";

    char *text = NULL;
    size_t len = 0;
    sh_json *root = NULL;
    if (sh_read_file(agent->hooks_config, &text, &len) == SH_FS_OK && len)
        root = sh_json_parse(text, len);
    free(text);

    if (!root || sh_json_type_of(root) != SH_JSON_OBJ) {
        if (root) sh_json_free(root);
        root = sh_json_new_obj();
        if (!root) return "failed";
    }

    /* The hooks container, in the shape this agent expects. */
    sh_json *hooks = (sh_json *)sh_json_obj_get(root, "hooks");
    if (!hooks) {
        hooks = sh_json_new_obj();
        if (!hooks) { sh_json_free(root); return "failed"; }
        sh_json_obj_set(root, "hooks", hooks);
    }

    sh_json *events = NULL;
    sh_json *groups = NULL;
    if (agent->hook_style == SH_HOOK_ZCODE) {
        if (!sh_json_obj_get(hooks, "enabled")) sh_json_obj_set(hooks, "enabled", sh_json_new_bool(1));
        events = (sh_json *)sh_json_obj_get(hooks, "events");
        if (!events) {
            events = sh_json_new_obj();
            if (!events) { sh_json_free(root); return "failed"; }
            sh_json_obj_set(hooks, "events", events);
        }
        groups = (sh_json *)sh_json_obj_get(events, "UserPromptSubmit");
    } else {
        groups = (sh_json *)sh_json_obj_get(hooks, "UserPromptSubmit");
    }

    /* Whether the array already belongs to the tree: an array we just
     * created has to be attached, and freed if it ends up empty. */
    int attached = 1;
    if (!groups) {
        groups = sh_json_new_arr();
        if (!groups) { sh_json_free(root); return "failed"; }
        attached = 0;
    }

    strip_our_hook(groups);

    const char *result;
    if (remove) {
        result = "removed";
        /*
         * Leave the file the way we found it: an empty array and an empty
         * hooks object are noise in somebody else's settings.
         */
        if (sh_json_arr_len(groups) == 0) {
            if (!attached) sh_json_free(groups);
            else if (agent->hook_style == SH_HOOK_ZCODE) {
                sh_json_obj_remove(events, "UserPromptSubmit");
                if (sh_json_obj_count(events) == 0) {
                    sh_json_obj_remove(hooks, "events");
                    /* Only the switch is left: that is ours, drop it too. */
                    if (sh_json_obj_count(hooks) == 1 && sh_json_obj_get(hooks, "enabled"))
                        sh_json_obj_remove(root, "hooks");
                }
            } else {
                sh_json_obj_remove(hooks, "UserPromptSubmit");
                if (sh_json_obj_count(hooks) == 0) sh_json_obj_remove(root, "hooks");
            }
        }
    } else {
        /* The hook runs the engine itself: one binary, no extra script. */
        char self[1024];
        if (!sh_self_path(self, sizeof(self))) {
            sh_json_free(root);
            return "failed";
        }

        sh_json *group = sh_json_new_obj();
        sh_json *list = sh_json_new_arr();
        sh_json *hook = sh_json_new_obj();
        sh_json_obj_set(hook, "type", sh_json_new_str("process"));
        sh_json_obj_set(hook, "command", sh_json_new_str(self));
        sh_json *args = sh_json_new_arr();
        sh_json_arr_push(args, sh_json_new_str("agent-first"));
        sh_json_arr_push(args, sh_json_new_str("--hook"));
        sh_json_obj_set(hook, "args", args);
        sh_json_obj_set(hook, "timeoutMs", sh_json_new_num(10000));
        /* A broken hook must never take the session down with it. */
        sh_json_obj_set(hook, "onError", sh_json_new_str("allow"));
        sh_json_obj_set(hook, "statusMessage", sh_json_new_str("skillctl: routing skills"));
        sh_json_arr_push(list, hook);
        sh_json_obj_set(group, "hooks", list);
        sh_json_arr_push(groups, group);
        result = "registered";

        /* Put the array back where it belongs.  When it was already there
         * we edited it in place, so putting it back would be a no-op at
         * best and a double free at worst. */
        const sh_json *placed = agent->hook_style == SH_HOOK_ZCODE
                                   ? sh_json_obj_get(events, "UserPromptSubmit")
                                   : sh_json_obj_get(hooks, "UserPromptSubmit");
        if (placed != groups) {
            if (agent->hook_style == SH_HOOK_ZCODE)
                sh_json_obj_set(events, "UserPromptSubmit", groups);
            else
                sh_json_obj_set(hooks, "UserPromptSubmit", groups);
        }
    }

    if (cli_dry_run) {
        sh_json_free(root);
        return result;
    }

    sh_jbuf buf;
    sh_jbuf_init(&buf);
    sh_json_write(root, &buf);
    char *parent = sh_path_parent(agent->hooks_config);
    if (parent) {
        sh_mkdir_p(parent);
        free(parent);
    }
    sh_fs_status st = sh_write_file(agent->hooks_config, buf.data, buf.len);
    sh_jbuf_free(&buf);
    sh_json_free(root);
    return st == SH_FS_OK ? result : "failed";
}

/* ---------------------------------------------------------- the payload */

/*
 * The hook gets the prompt on stdin.  A rule repeated on every turn stops
 * being read, and a continuation ("继续", "ok") or an explicit command has
 * nothing to route, so the decision is made here rather than by the model.
 */
static int prompt_wants_routing(const char *prompt) {
    if (!prompt) return 1; /* unknown payload: fail toward routing */

    const char *p = prompt;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (!*p) return 0;

    /* The user is driving: a slash command or an explicit engine call. */
    if (*p == '/') return 0;
    if (strstr(p, "skillctl") || strstr(p, "skill-router")) return 0;

    /* Too short to be a new intent; it is a continuation of the last one. */
    if (strlen(p) < 8) return 0;

    return 1;
}

/* The prompt from the hook payload, or NULL when there is none. */
static char *read_hook_prompt(void) {
    if (sh_stdin_is_tty()) return NULL; /* run by hand: no payload */

    size_t cap = 65536, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    for (;;) {
        if (len + 4096 >= cap) break;
        size_t n = fread(buf + len, 1, 4096, stdin);
        len += n;
        if (n < 4096) break;
    }
    buf[len] = '\0';

    char *prompt = NULL;
    if (len > 0) {
        sh_json *root = sh_json_parse(buf, len);
        if (root) {
            const char *p = sh_json_obj_str(root, "prompt");
            if (p) prompt = strdup(p);
            sh_json_free(root);
        }
    }
    free(buf);
    return prompt;
}

/*
 * The hook calls back into the engine: it reads the rule and prints it in
 * the shape an agent expects from a UserPromptSubmit hook.  Nothing else
 * may be written to stdout here, and saying nothing is a valid answer.
 */
static void print_hook_payload(void) {
    char *prompt = read_hook_prompt();
    int emit = prompt_wants_routing(prompt);
    free(prompt);
    if (!emit) return;

    sh_jw w;
    sh_jw_init(&w);
    sh_jw_obj_begin(&w);
    sh_jw_key(&w, "hookSpecificOutput");
    sh_jw_obj_begin(&w);
    sh_jw_key(&w, "hookEventName");
    sh_jw_str(&w, "UserPromptSubmit");
    sh_jw_key(&w, "additionalContext");
    sh_jw_str(&w, ROUTING_RULE);
    sh_jw_obj_end(&w);
    sh_jw_obj_end(&w);
    fwrite(sh_jw_text(&w), 1, sh_jw_len(&w), stdout);
    sh_jw_free(&w);
}

/* ------------------------------------------------------------- command */

int cmd_agent_first(int argc, char **argv) {
    int level = 3;
    int remove = 0;
    int hook_only = 0;
    int advisory = 0;

    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--remove") == 0) { remove = 1; continue; }
        if (strcmp(argv[i], "--hook") == 0) { hook_only = 1; continue; }
        if (strcmp(argv[i], "--policy") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "advisory") == 0) advisory = 1;
            else if (strcmp(v, "strict") != 0) {
                cli_error("unknown policy '%s' (expected strict or advisory)", v);
                return 2;
            }
            continue;
        }
        if (strncmp(argv[i], "--policy=", 9) == 0) {
            const char *v = argv[i] + 9;
            if (strcmp(v, "advisory") == 0) advisory = 1;
            else if (strcmp(v, "strict") != 0) {
                cli_error("unknown policy '%s' (expected strict or advisory)", v);
                return 2;
            }
            continue;
        }
        if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) {
            level = atoi(argv[++i]);
            continue;
        }
        if (strncmp(argv[i], "--level=", 8) == 0) {
            level = atoi(argv[i] + 8);
            continue;
        }
    }

    if (hook_only) {
        /*
         * Exit 0 whatever happens.  A UserPromptSubmit hook that exits 2
         * blocks the prompt, and a routing hint must never be able to stop
         * somebody from working.  Silence is the safe failure.
         */
        print_hook_payload();
        return 0;
    }

    if (level < 1 || level > 3) {
        cli_error("unknown level %d (expected 1, 2 or 3)", level);
        return 2;
    }

    const sh_config *cfg = cli_config();
    const char *home = cli_store_home();

    if (!cli_dry_run) sh_store_init(home);

    sh_scan_result scan;
    memset(&scan, 0, sizeof(scan));
    size_t imported = 0, present = 0;
    char *hash = NULL;

    if (remove) {
        /* Taking it back out must not touch the store: the skills are
         * still there, and the full view comes back with "skillctl link". */
        cli_note("Taking the routing rule back out ...");
    } else {
        /* Everything the machine has goes into the store first: the router
         * is useless if it cannot reach the other skills. */
        cli_note("Scanning and importing into %s ...", home);
        cli_scan_and_import(&scan, &imported, &present);
        cli_note("%zu imported, %zu already present.", imported, present);

        int router_imported = 0;
        hash = store_router(home, &router_imported);
        if (!hash) {
            cli_error("could not prepare the router skill");
            return 1;
        }
        if (!cli_dry_run) catalog_router(home, hash);
        cli_note("router skill ready: %s (%s)", ROUTER_SKILL_NAME, hash);
    }

    /* The full list of what each agent would have seen: it becomes the
     * fallback index, and it is what the router has to be able to reach. */
    const sh_unit **reps = NULL;
    size_t rep_count = 0;
    cli_catalog_units scratch;
    memset(&scratch, 0, sizeof(scratch));
    if (!remove) {
        cli_unique_units(&scan, &reps, &rep_count);
        char *catalog_path = sh_store_catalog_path(home);
        cli_units_with_catalog(&reps, &rep_count, catalog_path, &scratch);
        free(catalog_path);
    }

    sh_jw w;
    sh_jw_init(&w);
    sh_jw_obj_begin(&w);
    sh_jw_key(&w, "command");
    sh_jw_str(&w, "agent-first");
    sh_jw_key(&w, "dry_run");
    sh_jw_bool(&w, cli_dry_run);
    sh_jw_key(&w, "remove");
    sh_jw_bool(&w, remove);
    sh_jw_key(&w, "level");
    sh_jw_num(&w, level);
    sh_jw_key(&w, "policy");
    sh_jw_str(&w, advisory ? "advisory" : "strict");
    sh_jw_key(&w, "skill");
    sh_jw_str(&w, ROUTER_SKILL_NAME);
    sh_jw_key(&w, "id");
    sh_jw_str(&w, hash ? hash : "");
    sh_jw_key(&w, "imported");
    sh_jw_num(&w, (long long)imported);
    sh_jw_key(&w, "agents");
    sh_jw_arr_begin(&w);

    int failures = 0;
    int linked = 0;

    for (size_t a = 0; a < cfg->agent_count; a++) {
        const sh_agent *agent = &cfg->agents[a];
        if (cli_agent && strcmp(cli_agent, agent->id) != 0) continue;

        sh_fs_info info;
        if (sh_lstat(agent->root, &info) != SH_FS_OK) {
            cli_verbose_note("  %-12s root does not exist, skipping", agent->id);
            continue;
        }

        char *trash = NULL;
        char *backup = NULL;
        const char *skill_state = "linked";

        if (remove) {
            /* The view itself is restored by "skillctl link". */
            skill_state = "restored-by-link";
        } else if (advisory) {
            /* Advisory keeps whatever the agent can already see; the rule
             * and the hook are what change. */
            skill_state = "kept";
        } else if (!link_agent_router(agent, hash, &trash, &backup)) {
            skill_state = "failed";
            failures++;
        } else if (!advisory) {
            linked++;
            cli_link_list links =
                cli_links_for_agent(&scan, reps, rep_count, agent, cfg->view_scope_all);
            write_fallback_index(home, agent, &links);
            cli_link_list_free(&links);
            cli_note("  %-12s %s -> %s (1 skill: %s)", agent->id, agent->root,
                     sh_store_view_dir(home, agent->id), ROUTER_SKILL_NAME);
        } else {
            cli_note("  %-12s %s kept as is (advisory)", agent->id, agent->root);
        }

        const char *instr_state = "skipped";
        const char *hook_state = "skipped";
        if (level >= 2 && agent->instructions)
            instr_state = edit_instructions(agent->instructions, remove);
        else if (level >= 2)
            instr_state = "unsupported";

        if (level >= 3)
            hook_state = edit_hook(agent, remove);

        if (strcmp(instr_state, "failed") == 0 || strcmp(hook_state, "failed") == 0) failures++;

        sh_jw_obj_begin(&w);
        sh_jw_key(&w, "id");
        sh_jw_str(&w, agent->id);
        sh_jw_key(&w, "root");
        sh_jw_str(&w, agent->root);
        sh_jw_key(&w, "skill");
        sh_jw_str(&w, skill_state);
        sh_jw_key(&w, "instructions");
        sh_jw_str(&w, instr_state);
        sh_jw_key(&w, "instructions_path");
        sh_jw_str(&w, agent->instructions ? agent->instructions : "");
        sh_jw_key(&w, "hook");
        sh_jw_str(&w, hook_state);
        sh_jw_key(&w, "hook_path");
        sh_jw_str(&w, agent->hooks_config ? agent->hooks_config : "");
        sh_jw_key(&w, "backup");
        sh_jw_str(&w, backup ? backup : "");
        sh_jw_obj_end(&w);

        free(trash);
        free(backup);
    }

    sh_jw_arr_end(&w);
    sh_jw_key(&w, "linked");
    sh_jw_num(&w, (long long)linked);
    sh_jw_key(&w, "failures");
    sh_jw_num(&w, (long long)failures);
    sh_jw_obj_end(&w);
    sh_jw_free(&w);

    cli_catalog_units_free(&scratch);
    cli_units_free(reps);
    sh_scan_result_free(&scan);
    free(hash);

    if (!cli_json) {
        if (remove) {
            cli_note("");
            cli_note("The routing rule was taken out of the instruction files and the hooks.");
            cli_note("Run 'skillctl link' to give the agents their full skills view back.");
        } else {
            cli_note("");
            if (advisory) {
                cli_note("The agents keep their own skills; they are told to route through");
                cli_note("%s first. Run with --policy strict to make it the only skill.",
                         ROUTER_SKILL_NAME);
            } else {
                cli_note("Each agent now reaches every skill through %s.", ROUTER_SKILL_NAME);
                cli_note("Undo: 'skillctl link' restores the full view.");
            }
            cli_note("'skillctl agent-first --remove' takes the rule and the hook back out.");
        }
    }

    return failures ? 1 : 0;
}
