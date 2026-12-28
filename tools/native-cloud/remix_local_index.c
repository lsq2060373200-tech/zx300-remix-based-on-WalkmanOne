/* SPDX-License-Identifier: MIT
 * Experimental on-device MTPDB -> local-library.json index generator.
 * The device's libsqlite3 is loaded dynamically so this helper has no extra
 * link-time dependency beyond libc/cJSON.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cJSON.h"

typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

#define SQLITE_ROW 100
#define SQLITE_DONE 101

static int (*p_open)(const char *, sqlite3 **);
static int (*p_close)(sqlite3 *);
static int (*p_prepare)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
static int (*p_step)(sqlite3_stmt *);
static int (*p_finalize)(sqlite3_stmt *);
static const unsigned char *(*p_text)(sqlite3_stmt *, int);
static int (*p_int)(sqlite3_stmt *, int);
static const char *(*p_errmsg)(sqlite3 *);

static int load_sqlite(void) {
    void *h = dlopen("/system/lib/libsqlite3.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) h = dlopen("libsqlite3.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) return 0;
    p_open = dlsym(h, "sqlite3_open");
    p_close = dlsym(h, "sqlite3_close");
    p_prepare = dlsym(h, "sqlite3_prepare_v2");
    p_step = dlsym(h, "sqlite3_step");
    p_finalize = dlsym(h, "sqlite3_finalize");
    p_text = dlsym(h, "sqlite3_column_text");
    p_int = dlsym(h, "sqlite3_column_int");
    p_errmsg = dlsym(h, "sqlite3_errmsg");
    return p_open && p_close && p_prepare && p_step && p_finalize && p_text && p_int;
}

static const char *text(sqlite3_stmt *s, int col) {
    const unsigned char *v = p_text(s, col);
    return v ? (const char *)v : "";
}

static const char *format_name(int f) {
    switch (f) {
        case 4: return "WAV";
        case 5: return "MP3";
        case 6: return "WMA";
        case 7: return "AAC";
        case 14: return "FLAC";
        case 17: return "DSF";
        case 18: return "DFF";
        default: return "";
    }
}

int main(int argc, char **argv) {
    const char *dbpath = argc > 1 ? argv[1] : "/db/MTPDB.dat";
    const char *outpath = argc > 2 ? argv[2] : "/contents/.remix-diag/local-library.json";
    if (!load_sqlite()) {
        fprintf(stderr, "remix-local-index: libsqlite3 unavailable\n");
        return 1;
    }
    sqlite3 *db = NULL;
    if (p_open(dbpath, &db) != 0 || !db) {
        fprintf(stderr, "remix-local-index: open failed\n");
        return 1;
    }
    const char *sql =
        "WITH RECURSIVE tree(id,parent_id,filename,storage_no,path) AS ("
        " SELECT object_id,parent_id,filename,storage_no,filename FROM object_body WHERE parent_id=0"
        " UNION ALL"
        " SELECT o.object_id,o.parent_id,o.filename,o.storage_no,tree.path||'/'||o.filename"
        " FROM object_body o JOIN tree ON o.parent_id=tree.id"
        ")"
        " SELECT o.object_id,o.title,t.storage_no,o.format,o.is_high_resolution,"
        " a.value,ar.value,d.value,t.path"
        " FROM object_body o JOIN tree t ON t.id=o.object_id"
        " LEFT JOIN albums a ON a.id=o.album_id"
        " LEFT JOIN artists ar ON ar.id=o.artist_id"
        " LEFT JOIN object_ext_int d ON d.object_id=o.object_id AND d.akey=12"
        " WHERE o.object_type=2 AND o.media_type=1 AND o.group_id=1"
        " ORDER BY o.initial,o.sort_str,o.object_id";
    sqlite3_stmt *st = NULL;
    if (p_prepare(db, sql, -1, &st, NULL) != 0) {
        fprintf(stderr, "remix-local-index: prepare failed\n");
        p_close(db);
        return 1;
    }
    cJSON *root = cJSON_CreateObject();
    cJSON *items = cJSON_CreateArray();
    cJSON_AddItemToObject(root, "items", items);
    int count = 0;
    while (p_step(st) == SQLITE_ROW) {
        const char *path = text(st, 8);
        const char *rel = strchr(path, '/');
        if (rel) rel++; else rel = path;
        int storage = p_int(st, 2);
        char full[1024];
        snprintf(full, sizeof(full), "%s%s", storage == 1 ? "/contents/" : "/contents_ext/", rel);
        cJSON *it = cJSON_CreateObject();
        char id[32];
        snprintf(id, sizeof(id), "%d", p_int(st, 0));
        cJSON_AddStringToObject(it, "id", id);
        cJSON_AddStringToObject(it, "name", text(st, 1));
        cJSON_AddStringToObject(it, "artist", text(st, 6));
        cJSON_AddStringToObject(it, "album", text(st, 5));
        cJSON_AddNumberToObject(it, "duration", p_int(st, 7));
        cJSON_AddStringToObject(it, "format", format_name(p_int(st, 3)));
        cJSON_AddStringToObject(it, "source", storage == 1 ? "本机" : "SD卡");
        cJSON_AddStringToObject(it, "localPath", full);
        cJSON_AddBoolToObject(it, "local", 1);
        cJSON_AddBoolToObject(it, "artLocal", 1);
        cJSON_AddBoolToObject(it, "highRes", p_int(st, 4) ? 1 : 0);
        cJSON_AddItemToArray(items, it);
        count++;
    }
    p_finalize(st);
    p_close(db);
    cJSON_AddNumberToObject(root, "total", count);
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) return 1;
    char tmp[1200];
    snprintf(tmp, sizeof(tmp), "%s.tmp", outpath);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        free(json);
        return 1;
    }
    size_t len = strlen(json);
    size_t wrote = fwrite(json, 1, len, f);
    if (fclose(f) != 0 || wrote != len || rename(tmp, outpath) != 0) {
        unlink(tmp);
        free(json);
        return 1;
    }
    free(json);
    fprintf(stderr, "remix-local-index: %d tracks -> %s\n", count, outpath);
    return 0;
}

