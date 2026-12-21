#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "rt.h"

#define MAX_SETTINGS 64
#define MAX_INI_BYTES 65536
static struct { char key[32]; char val[64]; } kv[MAX_SETTINGS];
static int nkv;
static char ini_path[MAX_PATH];
static const char *defaults;

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = 0;
    return s;
}

void rt_config_load(const char *path, const char *template_text)
{
    snprintf(ini_path, sizeof ini_path, "%s", path);
    defaults = template_text;
    FILE *f = fopen(path, "rb");
    if (!f) {
        FILE *w = fopen(path, "wb");
        if (!w) {
            rt_log("[config] cannot write the default settings file; built-in defaults used\n");
            return;
        }
        fputs(template_text, w);
        fclose(w);
        rt_log("[config] wrote the default settings file\n");
        f = fopen(path, "rb");
        if (!f)
            return;
    }
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line), *eq = strchr(s, '=');
        if (!*s || *s == ';' || *s == '#' || !eq)
            continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        if (nkv >= MAX_SETTINGS || strlen(k) >= sizeof kv[0].key || strlen(v) >= sizeof kv[0].val) {
            rt_log("[config] skipped \"%s\" (too long or too many keys)\n", k);
            continue;
        }
        strcpy(kv[nkv].key, k);
        strcpy(kv[nkv++].val, v);
    }
    fclose(f);
}

static const char *key_line(const char *line, const char *key)
{
    size_t n = strlen(key);
    while (*line == ' ' || *line == '\t')
        line++;
    if (_strnicmp(line, key, n))
        return NULL;
    line += n;
    while (*line == ' ' || *line == '\t')
        line++;
    return *line == '=' ? line + 1 : NULL;
}

int rt_config_default(const char *key)
{
    for (const char *line = defaults; line && *line;) {
        const char *v = *line != ';' ? key_line(line, key) : NULL;
        if (v)
            return atoi(v);
        line = strchr(line, '\n');
        line = line ? line + 1 : NULL;
    }
    return 0;
}

int rt_config_int(const char *key)
{
    for (int i = nkv - 1; i >= 0; i--)
        if (!_stricmp(kv[i].key, key))
            return kv[i].val[0] ? atoi(kv[i].val) : rt_config_default(key);
    return rt_config_default(key);
}

static int ini_rewrite(const char *key, const char *val)
{
    char tmp[MAX_PATH + 4], *old = NULL;
    size_t n = 0;
    int ok = 0, done = 0;
    FILE *f = fopen(ini_path, "rb"), *w = NULL;
    if (f) {
        old = malloc(MAX_INI_BYTES + 1);
        n = old ? fread(old, 1, MAX_INI_BYTES + 1, f) : 0;
        fclose(f);
        if (!old || n > MAX_INI_BYTES)
            goto cleanup;
        old[n] = 0;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", ini_path);
    if (!(w = fopen(tmp, "wb")))
        goto cleanup;
    for (char *line = old; line && *line;) {
        char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) + 1 : strlen(line);
        if (!done && line[0] != ';' && key_line(line, key)) {
            fprintf(w, "%s=%s%s", key, val, len >= 2 && line[len - 2] == '\r' ? "\r\n" : "\n");
            done = 1;
        } else {
            fwrite(line, 1, len, w);
        }
        line += len;
    }
    if (!done)
        fprintf(w, "%s%s=%s\n", n && old[n - 1] != '\n' ? "\n" : "", key, val);
    ok = fclose(w) == 0;
    w = NULL;
    ok = ok && MoveFileExA(tmp, ini_path, MOVEFILE_REPLACE_EXISTING);
cleanup:
    if (w)
        fclose(w);
    free(old);
    return ok;
}

void rt_config_set_int(const char *key, int v)
{
    char val[16];
    snprintf(val, sizeof val, "%d", v);
    int i = nkv - 1;
    while (i >= 0 && _stricmp(kv[i].key, key))
        i--;
    if (i < 0 && nkv < MAX_SETTINGS && strlen(key) < sizeof kv[0].key)
        snprintf(kv[i = nkv++].key, sizeof kv[0].key, "%s", key);
    if (i >= 0)
        snprintf(kv[i].val, sizeof kv[0].val, "%s", val);
    if (!ini_path[0] || !ini_rewrite(key, val))
        rt_log("[config] cannot write %s=%s to the settings file\n", key, val);
}
