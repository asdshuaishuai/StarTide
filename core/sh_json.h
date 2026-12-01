/*
 * sh_json.h - minimal JSON reader and writer.
 *
 * The reader is used for skillctl's own config file.  The writer produces
 * the `--json` payloads consumed by the GUI.
 */
#ifndef SH_JSON_H
#define SH_JSON_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SH_JSON_NULL = 0,
    SH_JSON_BOOL,
    SH_JSON_NUM,
    SH_JSON_STR,
    SH_JSON_ARR,
    SH_JSON_OBJ
} sh_json_type;

typedef struct sh_json sh_json;

/* ------------------------------------------------------------- reading */

sh_json *sh_json_parse(const char *text, size_t len);
void sh_json_free(sh_json *j);

sh_json_type sh_json_type_of(const sh_json *j);
const sh_json *sh_json_obj_get(const sh_json *obj, const char *key);
size_t sh_json_arr_len(const sh_json *arr);
const sh_json *sh_json_arr_get(const sh_json *arr, size_t i);
const char *sh_json_as_str(const sh_json *j);
double sh_json_as_num(const sh_json *j);
int sh_json_as_bool(const sh_json *j);

/*
 * Object iteration.  Editing another tool's settings file means keeping
 * the keys we do not understand, so the tree has to be walkable and
 * writable, not just readable.
 */
size_t sh_json_obj_count(const sh_json *obj);
const char *sh_json_obj_key(const sh_json *obj, size_t i);
const sh_json *sh_json_obj_val(const sh_json *obj, size_t i);

/* Convenience: string value of key inside an object, or NULL. */
const char *sh_json_obj_str(const sh_json *obj, const char *key);
double sh_json_obj_num(const sh_json *obj, const char *key, double fallback);

/* ------------------------------------------------------------- writing */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} sh_jbuf;

void sh_jbuf_init(sh_jbuf *b);
void sh_jbuf_free(sh_jbuf *b);
void sh_jbuf_puts(sh_jbuf *b, const char *s);
void sh_jbuf_putc(sh_jbuf *b, char c);
void sh_jbuf_putn(sh_jbuf *b, const char *s, size_t n);

/* Append a quoted, escaped JSON string. */
void sh_jbuf_json_str(sh_jbuf *b, const char *s);

typedef struct {
    sh_jbuf buf;
    int depth;
    int need_comma[64];
    int in_key;
} sh_jw;

void sh_jw_init(sh_jw *w);
void sh_jw_free(sh_jw *w);
const char *sh_jw_text(sh_jw *w);
size_t sh_jw_len(sh_jw *w);

void sh_jw_obj_begin(sh_jw *w);
void sh_jw_obj_end(sh_jw *w);
void sh_jw_arr_begin(sh_jw *w);
void sh_jw_arr_end(sh_jw *w);
void sh_jw_key(sh_jw *w, const char *key);
void sh_jw_str(sh_jw *w, const char *value);
void sh_jw_num(sh_jw *w, long long value);
void sh_jw_numf(sh_jw *w, double value);
void sh_jw_bool(sh_jw *w, int value);
void sh_jw_null(sh_jw *w);
void sh_jw_raw(sh_jw *w, const char *json);

/* ------------------------------------------------------------- editing */

/* Builders.  The tree owns what it holds; sh_json_free releases it all. */
sh_json *sh_json_new_obj(void);
sh_json *sh_json_new_arr(void);
sh_json *sh_json_new_str(const char *s);
sh_json *sh_json_new_bool(int value);
sh_json *sh_json_new_num(double value);

/* Replace the value of key, or append it when the key is new. */
void sh_json_obj_set(sh_json *obj, const char *key, sh_json *value);

/* Drop a key.  Returns 1 when the key was there. */
int sh_json_obj_remove(sh_json *obj, const char *key);

/* Append to an array. */
void sh_json_arr_push(sh_json *arr, sh_json *value);

/* Remove the element at index i, freeing it.  Returns 1 when it existed. */
int sh_json_arr_remove(sh_json *arr, size_t i);

/*
 * Write a tree back out.  Numbers keep the text they were parsed from, so
 * a settings file that is read and written stays byte for byte the same
 * in the parts we did not touch.
 */
void sh_json_write(const sh_json *j, sh_jbuf *b);

#ifdef __cplusplus
}
#endif

#endif /* SH_JSON_H */
