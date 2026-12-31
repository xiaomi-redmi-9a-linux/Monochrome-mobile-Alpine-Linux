#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <gst/gst.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* C ABI exported by mono_core (core/src/linux_ffi.rs) */
typedef struct MonoLinuxHandle MonoLinuxHandle;
extern MonoLinuxHandle* mono_linux_init(const char *data_dir);
extern void mono_linux_free(MonoLinuxHandle *handle);
extern void mono_linux_free_str(char *s);
extern char* mono_linux_search_full(MonoLinuxHandle *handle, const char *query);
extern char* mono_linux_home_songs(MonoLinuxHandle *handle);
extern char* mono_linux_album_page(MonoLinuxHandle *handle, const char *album_id);
extern char* mono_linux_artist_page(MonoLinuxHandle *handle, const char *artist_id);
extern char* mono_linux_library_overview(MonoLinuxHandle *handle);
extern int mono_linux_toggle_like(MonoLinuxHandle *handle, const char *track_json);
extern int mono_linux_toggle_album(MonoLinuxHandle *handle, const char *album_json);
extern int mono_linux_toggle_artist(MonoLinuxHandle *handle, const char *artist_json);
extern void mono_linux_record_play(MonoLinuxHandle *handle, const char *track_json);
extern int mono_linux_is_liked(MonoLinuxHandle *handle, const char *track_id);
extern char* mono_linux_playlists_list(MonoLinuxHandle *handle);
extern char* mono_linux_playlist_create(MonoLinuxHandle *handle, const char *name);
extern void mono_linux_playlist_delete(MonoLinuxHandle *handle, const char *id);
extern int mono_linux_playlist_add_track(MonoLinuxHandle *handle, const char *playlist_id, const char *track_json);
extern void mono_linux_playlist_remove_track(MonoLinuxHandle *handle, const char *playlist_id, const char *track_id, int index);
extern int mono_linux_download_track(MonoLinuxHandle *handle, const char *track_json);
extern char* mono_linux_downloads_list(MonoLinuxHandle *handle);
extern void mono_linux_download_remove(MonoLinuxHandle *handle, const char *track_id);
extern void mono_linux_download_retry(MonoLinuxHandle *handle);
extern char* mono_linux_radio(MonoLinuxHandle *handle, const char *track_json);
extern char* mono_linux_home_overview(MonoLinuxHandle *handle);
extern char* mono_linux_podcasts_top(MonoLinuxHandle *handle, const char *query);
extern char* mono_linux_podcast_show(MonoLinuxHandle *handle, const char *show_id);
extern char* mono_linux_unreleased_artists(MonoLinuxHandle *handle);
extern char* mono_linux_unreleased_artist(MonoLinuxHandle *handle, const char *sheet_id);
extern char* mono_linux_unreleased_project(MonoLinuxHandle *handle, const char *sheet_id, const char *era);
extern char* mono_linux_account_status(MonoLinuxHandle *handle);
extern char* mono_linux_account_sign_in(MonoLinuxHandle *handle, const char *email, const char *password);
extern char* mono_linux_account_sign_up(MonoLinuxHandle *handle, const char *email, const char *password);
extern void mono_linux_account_sign_out(MonoLinuxHandle *handle);
extern void mono_linux_sync_now(MonoLinuxHandle *handle);
extern char* mono_linux_scrobble_state(MonoLinuxHandle *handle);
extern char* mono_linux_scrobble_login_lastfm(MonoLinuxHandle *handle, const char *username, const char *password);
extern char* mono_linux_scrobble_set_listenbrainz(MonoLinuxHandle *handle, const char *token, const char *url);
extern void mono_linux_scrobble_disconnect(MonoLinuxHandle *handle, const char *service);
extern void mono_linux_scrobble_playback(MonoLinuxHandle *handle, const char *track_json, int playing);
extern char* mono_linux_dsp_state(MonoLinuxHandle *handle);
extern char* mono_linux_dsp_apply_preset(MonoLinuxHandle *handle, const char *preset_id);
extern char* mono_linux_dsp_toggle(MonoLinuxHandle *handle, int enabled);
extern char* mono_linux_dsp_set_band(MonoLinuxHandle *handle, int idx, double gain);
extern char* mono_linux_dsp_reset(MonoLinuxHandle *handle);
extern char* mono_linux_playlist_export(MonoLinuxHandle *handle, const char *playlist_id, const char *out_path);
extern char* mono_linux_playlist_import(MonoLinuxHandle *handle, const char *file_path);
extern char* mono_linux_resolve_stream(MonoLinuxHandle *handle, const char *track_id, const char *quality);
extern char* mono_linux_fetch_lyrics(MonoLinuxHandle *handle, const char *track_json);
extern uint8_t* mono_linux_fetch_url(const char *url, size_t *out_len);
extern void mono_linux_free_bytes(uint8_t *ptr, size_t len);
extern void mono_linux_set_challenge_cb(void (*cb)(int));
extern void mono_linux_submit_token(MonoLinuxHandle *handle, const char *token);
extern void mono_linux_challenge_error(MonoLinuxHandle *handle);

/* --- Minimal JSON helpers --- */
static const char* skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static const char* skip_json_val(const char *p) {
    p = skip_ws(p);
    if (*p == '"') {
        p++;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1]) p += 2;
            else p++;
        }
        if (*p == '"') p++;
        return p;
    }
    if (*p == '{' || *p == '[') {
        char open = *p, close = (open == '{') ? '}' : ']';
        int depth = 1;
        p++;
        while (*p && depth > 0) {
            if (*p == '"') { p = skip_json_val(p); continue; }
            if (*p == open) depth++;
            else if (*p == close) depth--;
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

static char* json_dup_str_at(const char *p) {
    p = skip_ws(p);
    if (*p != '"') return g_strdup("");
    p++;
    GString *gs = g_string_new("");
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'n': g_string_append_c(gs, '\n'); break;
                case 'r': g_string_append_c(gs, '\r'); break;
                case 't': g_string_append_c(gs, '\t'); break;
                case '"': g_string_append_c(gs, '"'); break;
                case '\\': g_string_append_c(gs, '\\'); break;
                case '/': g_string_append_c(gs, '/'); break;
                default: g_string_append_c(gs, *p); break;
            }
            p++;
        } else {
            g_string_append_c(gs, *p++);
        }
    }
    return g_string_free(gs, FALSE);
}

static char* json_obj_get_str(const char *obj_start, const char *obj_end, const char *key) {
    const char *p = skip_ws(obj_start);
    if (*p != '{') return g_strdup("");
    p++;
    size_t klen = strlen(key);
    while (p < obj_end && *p) {
        p = skip_ws(p);
        if (*p == '}' || !*p) break;
        if (*p == ',') { p++; continue; }
        if (*p != '"') break;
        const char *ks = p + 1;
        p = skip_json_val(p);
        size_t actual_klen = (size_t)((p - 1) - ks);
        p = skip_ws(p);
        if (*p == ':') p++;
        p = skip_ws(p);
        const char *vend = skip_json_val(p);
        if (actual_klen == klen && strncmp(ks, key, klen) == 0) {
            if (*p == '"') return json_dup_str_at(p);
            return g_strndup(p, (gsize)(vend - p));
        }
        p = vend;
    }
    return g_strdup("");
}

static const char* json_obj_find_val(const char *obj_start, const char *obj_end, const char *key, const char **out_end) {
    const char *p = skip_ws(obj_start);
    if (*p != '{') return NULL;
    p++;
    size_t klen = strlen(key);
    while (p < obj_end && *p) {
        p = skip_ws(p);
        if (*p == '}' || !*p) break;
        if (*p == ',') { p++; continue; }
        if (*p != '"') break;
        const char *ks = p + 1;
        p = skip_json_val(p);
        size_t actual_klen = (size_t)((p - 1) - ks);
        p = skip_ws(p);
        if (*p == ':') p++;
        p = skip_ws(p);
        const char *vend = skip_json_val(p);
        if (actual_klen == klen && strncmp(ks, key, klen) == 0) {
            if (out_end) *out_end = vend;
            return p;
        }
        p = vend;
    }
    return NULL;
}

typedef struct {
    char *id;
    char *title;
    char *artist;
    char *album;
    char *artwork;
    char *raw_json;
    gint64 duration_ms;
} TrackItem;

static void track_free(TrackItem *t) {
    if (!t) return;
    g_free(t->id);
    g_free(t->title);
    g_free(t->artist);
    g_free(t->album);
    g_free(t->artwork);
    g_free(t->raw_json);
    g_free(t);
}

static TrackItem* track_dup(const TrackItem *src) {
    TrackItem *t = g_new0(TrackItem, 1);
    t->id = g_strdup(src->id);
    t->title = g_strdup(src->title);
    t->artist = g_strdup(src->artist);
    t->album = g_strdup(src->album);
    t->artwork = g_strdup(src->artwork);
    t->raw_json = g_strdup(src->raw_json);
    t->duration_ms = src->duration_ms;
    return t;
}

typedef struct {
    char *id;
    char *title;
    char *artist;
    char *year;
    char *kind;
    char *raw_json;
} AlbumItem;

static void album_free(AlbumItem *a) {
    if (!a) return;
    g_free(a->id);
    g_free(a->title);
    g_free(a->artist);
    g_free(a->year);
    g_free(a->kind);
    g_free(a->raw_json);
    g_free(a);
}

typedef struct {
    char *id;
    char *name;
    char *raw_json;
} ArtistItem;

static void artist_free(ArtistItem *a) {
    if (!a) return;
    g_free(a->id);
    g_free(a->name);
    g_free(a->raw_json);
    g_free(a);
}

typedef struct {
    char *id;
    char *name;
    int count;
    GPtrArray *tracks;
} PlaylistItem;

static void playlist_free(PlaylistItem *pl) {
    if (!pl) return;
    g_free(pl->id);
    g_free(pl->name);
    if (pl->tracks) g_ptr_array_unref(pl->tracks);
    g_free(pl);
}

static GPtrArray* parse_tracks_array(const char *arr_start, const char *arr_end) {
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    if (!arr_start) return arr;
    const char *p = skip_ws(arr_start);
    if (*p != '[') return arr;
    p++;
    while ((!arr_end || p < arr_end) && *p) {
        p = skip_ws(p);
        if (*p == ']' || !*p) break;
        if (*p == ',') { p++; continue; }
        const char *end = skip_json_val(p);
        if (*p == '{') {
            TrackItem *t = g_new0(TrackItem, 1);
            t->id = json_obj_get_str(p, end, "id");
            t->title = json_obj_get_str(p, end, "title");
            t->artist = json_obj_get_str(p, end, "artist");
            t->album = json_obj_get_str(p, end, "album");
            t->artwork = json_obj_get_str(p, end, "artwork");
            t->raw_json = json_obj_get_str(p, end, "raw");
            char *dur = json_obj_get_str(p, end, "duration_ms");
            t->duration_ms = g_ascii_strtoll(dur, NULL, 10);
            g_free(dur);
            g_ptr_array_add(arr, t);
        }
        p = end;
    }
    return arr;
}

static GPtrArray* parse_albums_array(const char *arr_start, const char *arr_end) {
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify)album_free);
    if (!arr_start) return arr;
    const char *p = skip_ws(arr_start);
    if (*p != '[') return arr;
    p++;
    while ((!arr_end || p < arr_end) && *p) {
        p = skip_ws(p);
        if (*p == ']' || !*p) break;
        if (*p == ',') { p++; continue; }
        const char *end = skip_json_val(p);
        if (*p == '{') {
            AlbumItem *a = g_new0(AlbumItem, 1);
            a->id = json_obj_get_str(p, end, "id");
            a->title = json_obj_get_str(p, end, "title");
            a->artist = json_obj_get_str(p, end, "artist");
            a->year = json_obj_get_str(p, end, "year");
            a->kind = json_obj_get_str(p, end, "kind");
            a->raw_json = json_obj_get_str(p, end, "raw");
            g_ptr_array_add(arr, a);
        }
        p = end;
    }
    return arr;
}

static GPtrArray* parse_artists_array(const char *arr_start, const char *arr_end) {
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify)artist_free);
    if (!arr_start) return arr;
    const char *p = skip_ws(arr_start);
    if (*p != '[') return arr;
    p++;
    while ((!arr_end || p < arr_end) && *p) {
        p = skip_ws(p);
        if (*p == ']' || !*p) break;
        if (*p == ',') { p++; continue; }
        const char *end = skip_json_val(p);
        if (*p == '{') {
            ArtistItem *a = g_new0(ArtistItem, 1);
            a->id = json_obj_get_str(p, end, "id");
            a->name = json_obj_get_str(p, end, "name");
            a->raw_json = json_obj_get_str(p, end, "raw");
            g_ptr_array_add(arr, a);
        }
        p = end;
    }
    return arr;
}

static GPtrArray* parse_playlists_json(const char *json) {
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify)playlist_free);
    if (!json) return arr;
    const char *p = skip_ws(json);
    if (*p != '[') return arr;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == ']' || !*p) break;
        if (*p == ',') { p++; continue; }
        const char *end = skip_json_val(p);
        if (*p == '{') {
            PlaylistItem *pl = g_new0(PlaylistItem, 1);
            pl->id = json_obj_get_str(p, end, "id");
            pl->name = json_obj_get_str(p, end, "name");
            char *cnt = json_obj_get_str(p, end, "count");
            pl->count = (int)g_ascii_strtoll(cnt, NULL, 10);
            g_free(cnt);
            const char *te = NULL;
            const char *ts = json_obj_find_val(p, end, "tracks", &te);
            pl->tracks = parse_tracks_array(ts, te);
            g_ptr_array_add(arr, pl);
        }
        p = end;
    }
    return arr;
}

typedef struct {
    gint64 time_ms;
    char *text;
    GtkWidget *row;
    GtkWidget *lbl;
} LyricItem;

static void lyric_free(LyricItem *l) {
    if (!l) return;
    g_free(l->text);
    g_free(l);
}

/* Row action metadata for unified list activation */
enum {
    ROW_TRACK = 1,
    ROW_ALBUM = 2,
    ROW_ARTIST = 3,
    ROW_PLAYLIST = 4,
    ROW_PODCAST = 5,
    ROW_UNRELEASED_ARTIST = 6,
    ROW_UNRELEASED_ERA = 7
};

typedef struct {
    int kind;
    int index;
    GPtrArray *track_pool; /* weak ref to the list's track pool */
    char *id;
    char *title;
    char *extra;
} RowAction;

static void row_action_free(gpointer data, GClosure *closure) {
    RowAction *ra = (RowAction*)data;
    if (!ra) return;
    g_free(ra->id);
    g_free(ra->title);
    g_free(ra->extra);
    g_free(ra);
}

typedef struct {
    MonoLinuxHandle *core;
    char *data_dir;
    GtkWidget *window;
    GtkWidget *main_stack;

    /* Browse page */
    GtkWidget *tab_btns[4];
    GtkWidget *search_box;
    GtkWidget *search_entry;
    GtkWidget *sub_bar;
    GtkWidget *list_box;
    GtkWidget *status_lbl;
    GtkWidget *quality_btn;
    GtkWidget *art_img;
    GtkWidget *np_title;
    GtkWidget *np_artist;
    GtkWidget *play_btn;
    GtkWidget *progress_scale;
    GtkWidget *time_lbl;

    /* Detail page (Album / Artist / Playlist) */
    GtkWidget *detail_title_lbl;
    GtkWidget *detail_sub_lbl;
    GtkWidget *detail_save_btn;
    GtkWidget *detail_export_btn;
    GtkWidget *detail_play_btn;
    GtkWidget *detail_list;
    int detail_kind; /* 0=none, 1=album, 2=artist, 3=playlist */
    char *detail_id;
    char *detail_raw_json;
    gboolean detail_saved;
    GPtrArray *detail_tracks;
    GPtrArray *detail_albums;

    /* Now Playing page */
    GtkCssProvider *np_bg_css;
    GtkWidget *np_stack;
    GtkWidget *np_dock_btns[3];
    GtkWidget *np_like_btn;
    GtkWidget *np_quality_lbl;
    GtkWidget *np_big_art;
    GtkWidget *np_big_title;
    GtkWidget *np_big_artist;
    GtkWidget *np_big_album;
    GtkWidget *np_progress_scale;
    GtkWidget *np_time_lbl;
    GtkWidget *np_time_tot;
    GtkWidget *np_play_btn;
    GtkWidget *shuffle_btn;
    GtkWidget *repeat_btn;

    /* Lyrics & Queue pages */
    GtkWidget *lyrics_scroll;
    GtkWidget *lyrics_list;
    GtkWidget *lyrics_hdr_lbl;
    GPtrArray *lyrics_lines;
    int active_lyric_idx;
    gboolean lyrics_synced;
    GtkWidget *queue_list;
    GtkWidget *queue_hdr_lbl;

    /* Data pools */
    GHashTable *art_cache;
    GMutex art_mutex;
    GPtrArray *search_tracks;
    GPtrArray *search_albums;
    GPtrArray *search_artists;
    GPtrArray *browse_tracks;
    GPtrArray *browse_albums;
    GPtrArray *browse_artists;
    GPtrArray *playlists;

    /* Playback & EQ state */
    GstElement *playbin;
    GstElement *eq_elem;
    GDBusConnection *dbus_conn;
    guint mpris_owner_id;
    gboolean eq_updating;
    GtkWidget *extras_stack;
    GtkWidget *extras_tab_btns[3];
    GtkWidget *acc_box;
    GtkWidget *scr_box;
    GtkWidget *eq_box;
    GtkWidget *eq_switch;
    GtkWidget *eq_sliders[10];
    GtkWidget *eq_preset_btns[24];
    char *eq_preset_ids[24];
    int eq_preset_count;
    gboolean is_playing;
    int current_tab;     /* 0=Search, 1=Discover, 2=Library, 3=Playlists */
    int search_filter;   /* 0=Tracks, 1=Albums, 2=Artists */
    int discover_filter; /* 0=Songs, 1=Albums, 2=Artists, 3=Podcasts, 4=Unreleased */
    int library_filter;  /* 0=Liked, 1=Albums, 2=Artists, 3=History, 4=Downloads */
    int quality_idx;     /* 0=low, 1=high, 2=lossless */
    gboolean shuffle;
    int repeat_mode;     /* 0=off, 1=all, 2=one */
    GPtrArray *queue;
    int queue_idx;
    guint play_seq;
    GtkWidget *challenge_win;
} AppState;

static AppState g_app;

static const char *QUALITY_PARAMS[] = { "low", "high", "lossless" };
static const char *QUALITY_LABELS[] = { "Data saver", "High", "Lossless" };

static void load_quality_pref(AppState *app) {
    app->quality_idx = 1;
    char *path = g_build_filename(app->data_dir, "quality.txt", NULL);
    char *contents = NULL;
    if (g_file_get_contents(path, &contents, NULL, NULL) && contents) {
        g_strstrip(contents);
        for (int i = 0; i < 3; i++) {
            if (strcmp(contents, QUALITY_PARAMS[i]) == 0) {
                app->quality_idx = i;
                break;
            }
        }
        g_free(contents);
    }
    g_free(path);
}

static void save_quality_pref(AppState *app) {
    char *path = g_build_filename(app->data_dir, "quality.txt", NULL);
    g_file_set_contents(path, QUALITY_PARAMS[app->quality_idx], -1, NULL);
    g_free(path);
}

static void update_quality_ui(AppState *app) {
    char *lbl = g_strdup_printf("Q: %s", QUALITY_LABELS[app->quality_idx]);
    gtk_button_set_label(GTK_BUTTON(app->quality_btn), lbl);
    g_free(lbl);
    if (app->np_quality_lbl)
        gtk_label_set_text(GTK_LABEL(app->np_quality_lbl), QUALITY_LABELS[app->quality_idx]);
}

static void clear_container(GtkWidget *box) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList *l = children; l; l = l->next)
        gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(children);
}

static void play_queue_at(AppState *app, int idx);
static void refresh_queue_ui(AppState *app);
static void open_album_detail(const char *album_id, const char *title);
static void open_artist_detail(const char *artist_id, const char *name);
static void open_playlist_detail(int pl_idx);
static void open_podcast_detail(const char *show_id, const char *title);
static void open_unreleased_artist_detail(const char *sheet_id, const char *name);
static void open_unreleased_project_detail(const char *sheet_id, const char *era);
static void load_playlists_tab(AppState *app);
static void load_discover_view(AppState *app);
static void render_library_view(AppState *app);
static void on_open_extras(GtkButton *b, gpointer d);
static void mpris_emit_changed(void);

static void set_queue_and_play(GPtrArray *pool, int idx) {
    if (!pool || idx < 0 || idx >= (int)pool->len) return;
    if (g_app.queue) g_ptr_array_unref(g_app.queue);
    g_app.queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    for (guint i = 0; i < pool->len; i++) {
        TrackItem *t = (TrackItem*)g_ptr_array_index(pool, i);
        g_ptr_array_add(g_app.queue, track_dup(t));
    }
    play_queue_at(&g_app, idx);
}

static void update_np_like_btn(AppState *app) {
    if (!app->queue || app->queue_idx < 0 || app->queue_idx >= (int)app->queue->len) {
        gtk_button_set_label(GTK_BUTTON(app->np_like_btn), "♡");
        return;
    }
    TrackItem *t = (TrackItem*)g_ptr_array_index(app->queue, app->queue_idx);
    int liked = mono_linux_is_liked(app->core, t->id);
    gtk_button_set_label(GTK_BUTTON(app->np_like_btn), liked ? "♥" : "♡");
}

static void on_np_like_clicked(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue_idx < 0 || g_app.queue_idx >= (int)g_app.queue->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx);
    if (t->raw_json && t->raw_json[0] == '{') {
        mono_linux_toggle_like(g_app.core, t->raw_json);
        update_np_like_btn(&g_app);
    }
}

static void on_add_queue_clicked(GtkButton *btn, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (!t) return;
    if (!g_app.queue)
        g_app.queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    g_ptr_array_add(g_app.queue, track_dup(t));
    refresh_queue_ui(&g_app);
    char *st = g_strdup_printf("Added to queue (%u)", g_app.queue->len);
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
    g_free(st);
}

static void on_like_clicked(GtkButton *btn, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (t && t->raw_json && t->raw_json[0] == '{') {
        mono_linux_toggle_like(g_app.core, t->raw_json);
        int liked = mono_linux_is_liked(g_app.core, t->id);
        gtk_button_set_label(btn, liked ? "♥" : "♡");
        update_np_like_btn(&g_app);
    }
}

static void on_add_to_playlist_clicked(GtkButton *btn, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (!t || !t->raw_json || t->raw_json[0] != '{') return;

    char *json = mono_linux_playlists_list(g_app.core);
    GPtrArray *pls = parse_playlists_json(json);
    mono_linux_free_str(json);

    GtkWidget *dlg = gtk_dialog_new_with_buttons(
        "Add to Playlist", GTK_WINDOW(g_app.window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Cancel", GTK_RESPONSE_CANCEL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 500, 420);

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(vbox, 12);
    gtk_widget_set_margin_end(vbox, 12);
    gtk_widget_set_margin_top(vbox, 12);
    gtk_widget_set_margin_bottom(vbox, 12);

    GtkWidget *new_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(new_entry), "Or type new playlist name...");
    gtk_box_pack_start(GTK_BOX(vbox), new_entry, FALSE, FALSE, 0);
    gtk_dialog_add_button(GTK_DIALOG(dlg), "Create & Add", 100);

    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(sc, TRUE);
    GtkWidget *lb = gtk_list_box_new();
    for (guint i = 0; i < pls->len; i++) {
        PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(pls, i);
        char *txt = g_strdup_printf("%s  (%d tracks)", pl->name, pl->count);
        GtkWidget *lbl = gtk_label_new(txt);
        g_free(txt);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_widget_set_margin_top(lbl, 12);
        gtk_widget_set_margin_bottom(lbl, 12);
        gtk_widget_set_margin_start(lbl, 10);
        gtk_container_add(GTK_CONTAINER(lb), lbl);
    }
    gtk_container_add(GTK_CONTAINER(sc), lb);
    gtk_box_pack_start(GTK_BOX(vbox), sc, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(content), vbox);
    gtk_widget_show_all(dlg);

    int resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (resp == 100) {
        const char *name = gtk_entry_get_text(GTK_ENTRY(new_entry));
        if (name && name[0]) {
            char *pid = mono_linux_playlist_create(g_app.core, name);
            mono_linux_playlist_add_track(g_app.core, pid, t->raw_json);
            mono_linux_free_str(pid);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Created playlist & added track");
        }
    } else if (resp == GTK_RESPONSE_CANCEL || resp == GTK_RESPONSE_DELETE_EVENT) {
        GtkListBoxRow *sel = gtk_list_box_get_selected_row(GTK_LIST_BOX(lb));
        if (resp != GTK_RESPONSE_CANCEL && resp != GTK_RESPONSE_DELETE_EVENT && sel) {
            /* handled below */
        }
    }
    /* Check if user selected an existing playlist and clicked/activated it? Use selection + Add button */
    GtkListBoxRow *sel = gtk_list_box_get_selected_row(GTK_LIST_BOX(lb));
    if (resp == GTK_RESPONSE_NONE && sel) {
        int idx = gtk_list_box_row_get_index(sel);
        if (idx >= 0 && idx < (int)pls->len) {
            PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(pls, (guint)idx);
            mono_linux_playlist_add_track(g_app.core, pl->id, t->raw_json);
        }
    }
    if (resp == 100 && (!gtk_entry_get_text(GTK_ENTRY(new_entry))[0]) && sel) {
        int idx = gtk_list_box_row_get_index(sel);
        if (idx >= 0 && idx < (int)pls->len) {
            PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(pls, (guint)idx);
            mono_linux_playlist_add_track(g_app.core, pl->id, t->raw_json);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Added to playlist");
        }
    }

    gtk_widget_destroy(dlg);
    g_ptr_array_unref(pls);
}

static void on_np_add_pl_clicked(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue_idx < 0 || g_app.queue_idx >= (int)g_app.queue->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx);
    on_add_to_playlist_clicked(b, t);
}

static void on_download_track_clicked(GtkButton *b, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (!t || !t->raw_json || t->raw_json[0] != '{') return;
    if (mono_linux_download_track(g_app.core, t->raw_json)) {
        gtk_button_set_label(b, "✓");
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Queued for offline download");
    }
}

static void on_np_dl_clicked(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue_idx < 0 || g_app.queue_idx >= (int)g_app.queue->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx);
    on_download_track_clicked(b, t);
}

typedef struct {
    GPtrArray *tracks;
} RadioResult;

static gboolean on_radio_ready(gpointer data) {
    RadioResult *rr = (RadioResult*)data;
    if (rr->tracks && rr->tracks->len > 0) {
        set_queue_and_play(rr->tracks, 0);
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Playing Radio Mix");
    } else {
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "No radio tracks found");
    }
    if (rr->tracks) g_ptr_array_unref(rr->tracks);
    g_free(rr);
    return FALSE;
}

static gpointer radio_worker(gpointer data) {
    char *raw = (char*)data;
    char *json = mono_linux_radio(g_app.core, raw);
    RadioResult *rr = g_new0(RadioResult, 1);
    rr->tracks = parse_tracks_array(json, NULL);
    mono_linux_free_str(json);
    g_free(raw);
    g_idle_add(on_radio_ready, rr);
    return NULL;
}

static void on_np_radio_clicked(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue_idx < 0 || g_app.queue_idx >= (int)g_app.queue->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx);
    if (!t->raw_json || t->raw_json[0] != '{') return;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Starting Radio...");
    g_thread_new("mono-radio", radio_worker, g_strdup(t->raw_json));
}

static void on_list_row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    GtkWidget *child = gtk_bin_get_child(GTK_BIN(row));
    if (!child) return;
    RowAction *ra = (RowAction*)g_object_get_data(G_OBJECT(child), "row-action");
    if (!ra) return;

    if (ra->kind == ROW_TRACK) {
        set_queue_and_play(ra->track_pool, ra->index);
    } else if (ra->kind == ROW_ALBUM) {
        open_album_detail(ra->id, ra->title);
    } else if (ra->kind == ROW_ARTIST) {
        open_artist_detail(ra->id, ra->title);
    } else if (ra->kind == ROW_PLAYLIST) {
        open_playlist_detail(ra->index);
    } else if (ra->kind == ROW_PODCAST) {
        open_podcast_detail(ra->id, ra->title);
    } else if (ra->kind == ROW_UNRELEASED_ARTIST) {
        open_unreleased_artist_detail(ra->id, ra->title);
    } else if (ra->kind == ROW_UNRELEASED_ERA) {
        open_unreleased_project_detail(ra->id, ra->extra);
    }
}

static void add_section_header(GtkWidget *list_box, const char *text) {
    GtkWidget *lbl = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_widget_set_margin_start(lbl, 12);
    gtk_widget_set_margin_top(lbl, 12);
    gtk_widget_set_margin_bottom(lbl, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "section-hdr");
    gtk_container_add(GTK_CONTAINER(list_box), lbl);
}

static void on_detail_remove_pl_track(GtkButton *btn, gpointer user_data) {
    int idx = GPOINTER_TO_INT(user_data);
    if (g_app.detail_kind != 3 || !g_app.detail_id || !g_app.detail_tracks) return;
    if (idx < 0 || idx >= (int)g_app.detail_tracks->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(g_app.detail_tracks, (guint)idx);
    mono_linux_playlist_remove_track(g_app.core, g_app.detail_id, t->id, idx);

    /* Refresh playlist detail */
    char *json = mono_linux_playlists_list(g_app.core);
    if (g_app.playlists) g_ptr_array_unref(g_app.playlists);
    g_app.playlists = parse_playlists_json(json);
    mono_linux_free_str(json);
    for (guint i = 0; i < g_app.playlists->len; i++) {
        PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(g_app.playlists, i);
        if (strcmp(pl->id, g_app.detail_id) == 0) {
            open_playlist_detail((int)i);
            return;
        }
    }
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "browse");
}

static void on_track_radio_clicked(GtkButton *b, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (!t || !t->raw_json || t->raw_json[0] != '{') return;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Starting Radio...");
    g_thread_new("mono-radio", radio_worker, g_strdup(t->raw_json));
}

static void on_pop_action(GtkButton *b, gpointer pop) {
    gtk_popover_popdown(GTK_POPOVER(pop));
}

static void on_track_more_clicked(GtkButton *btn, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (!t) return;
    int pl_idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "pl-idx"));
    gboolean allow_rm = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "allow-rm"));

    GtkWidget *pop = gtk_popover_new(GTK_WIDGET(btn));
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);

    GtkWidget *b_q = gtk_button_new_with_label("＋  Add to Queue");
    GtkWidget *b_p = gtk_button_new_with_label("♫  Add to Playlist");
    GtkWidget *b_d = gtk_button_new_with_label("⬇  Download Offline");
    GtkWidget *b_r = gtk_button_new_with_label("📻  Start Radio");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_q), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_p), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_d), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_r), "pop-btn");
    g_signal_connect(b_q, "clicked", G_CALLBACK(on_add_queue_clicked), t);
    g_signal_connect(b_q, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_p, "clicked", G_CALLBACK(on_add_to_playlist_clicked), t);
    g_signal_connect(b_p, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_d, "clicked", G_CALLBACK(on_download_track_clicked), t);
    g_signal_connect(b_d, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_r, "clicked", G_CALLBACK(on_track_radio_clicked), t);
    g_signal_connect(b_r, "clicked", G_CALLBACK(on_pop_action), pop);

    gtk_box_pack_start(GTK_BOX(box), b_q, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_p, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_r, FALSE, FALSE, 0);

    if (allow_rm) {
        GtkWidget *b_rm = gtk_button_new_with_label("✕  Remove from Playlist");
        gtk_style_context_add_class(gtk_widget_get_style_context(b_rm), "pop-btn");
        g_signal_connect(b_rm, "clicked", G_CALLBACK(on_detail_remove_pl_track), GINT_TO_POINTER(pl_idx));
        g_signal_connect(b_rm, "clicked", G_CALLBACK(on_pop_action), pop);
        gtk_box_pack_start(GTK_BOX(box), b_rm, FALSE, FALSE, 0);
    }

    gtk_container_add(GTK_CONTAINER(pop), box);
    gtk_widget_show_all(box);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static GdkPixbuf* round_pixbuf(GdkPixbuf *src, int radius) {
    if (!src) return NULL;
    int w = gdk_pixbuf_get_width(src);
    int h = gdk_pixbuf_get_height(src);
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surf);
    double r = (double)radius;
    cairo_new_sub_path(cr);
    cairo_arc(cr, w - r, r, r, -G_PI_2, 0);
    cairo_arc(cr, w - r, h - r, r, 0, G_PI_2);
    cairo_arc(cr, r, h - r, r, G_PI_2, G_PI);
    cairo_arc(cr, r, r, r, G_PI, 3 * G_PI_2);
    cairo_close_path(cr);
    cairo_clip(cr);
    gdk_cairo_set_source_pixbuf(cr, src, 0, 0);
    cairo_paint(cr);
    GdkPixbuf *out = gdk_pixbuf_get_from_surface(surf, 0, 0, w, h);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    return out;
}

static void set_btn_icon(GtkWidget *btn, const char *icon_name, int px_size) {
    GtkWidget *img = gtk_image_new_from_icon_name(icon_name, GTK_ICON_SIZE_BUTTON);
    gtk_image_set_pixel_size(GTK_IMAGE(img), px_size);
    gtk_button_set_image(GTK_BUTTON(btn), img);
    gtk_button_set_label(GTK_BUTTON(btn), NULL);
    gtk_button_set_always_show_image(GTK_BUTTON(btn), TRUE);
}

typedef struct {
    GtkWidget *img;
    char *url;
    GdkPixbuf *pb;
} ThumbReq;

static gboolean on_thumb_ready(gpointer data) {
    ThumbReq *tr = (ThumbReq*)data;
    if (tr->img) {
        g_object_remove_weak_pointer(G_OBJECT(tr->img), (gpointer*)&tr->img);
        if (tr->pb && GTK_IS_IMAGE(tr->img))
            gtk_image_set_from_pixbuf(GTK_IMAGE(tr->img), tr->pb);
    }
    if (tr->pb) g_object_unref(tr->pb);
    g_free(tr->url);
    g_free(tr);
    return FALSE;
}

static gpointer thumb_worker(gpointer data) {
    ThumbReq *tr = (ThumbReq*)data;
    size_t len = 0;
    uint8_t *bytes = mono_linux_fetch_url(tr->url, &len);
    if (bytes && len > 0) {
        GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
        if (gdk_pixbuf_loader_write(loader, bytes, len, NULL)) {
            gdk_pixbuf_loader_close(loader, NULL);
            GdkPixbuf *pb = gdk_pixbuf_loader_get_pixbuf(loader);
            if (pb) {
                GdkPixbuf *sc = gdk_pixbuf_scale_simple(pb, 68, 68, GDK_INTERP_BILINEAR);
                if (sc) {
                    GdkPixbuf *rnd = round_pixbuf(sc, 12);
                    g_object_unref(sc);
                    if (rnd) {
                        g_mutex_lock(&g_app.art_mutex);
                        if (g_app.art_cache && !g_hash_table_contains(g_app.art_cache, tr->url))
                            g_hash_table_insert(g_app.art_cache, g_strdup(tr->url), g_object_ref(rnd));
                        g_mutex_unlock(&g_app.art_mutex);
                        tr->pb = rnd;
                    }
                }
            }
        }
        g_object_unref(loader);
    }
    if (bytes) mono_linux_free_bytes(bytes, len);
    g_idle_add(on_thumb_ready, tr);
    return NULL;
}

static void load_thumb_into(GtkWidget *img, const char *url) {
    if (!url || strncmp(url, "http", 4) != 0) return;
    g_mutex_lock(&g_app.art_mutex);
    GdkPixbuf *cached = g_app.art_cache ? (GdkPixbuf*)g_hash_table_lookup(g_app.art_cache, url) : NULL;
    if (cached) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(img), cached);
        g_mutex_unlock(&g_app.art_mutex);
        return;
    }
    g_mutex_unlock(&g_app.art_mutex);

    ThumbReq *tr = g_new0(ThumbReq, 1);
    tr->img = img;
    tr->url = g_strdup(url);
    g_object_add_weak_pointer(G_OBJECT(img), (gpointer*)&tr->img);
    g_thread_new("mono-thumb", thumb_worker, tr);
}

static void add_track_row(GtkWidget *list_box, GPtrArray *pool, int idx, TrackItem *t, gboolean allow_pl_remove) {
    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_set_margin_start(row_box, 14);
    gtk_widget_set_margin_end(row_box, 10);
    gtk_widget_set_margin_top(row_box, 12);
    gtk_widget_set_margin_bottom(row_box, 12);

    RowAction *ra = g_new0(RowAction, 1);
    ra->kind = ROW_TRACK;
    ra->index = idx;
    ra->track_pool = pool;
    g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)g_free);

    GtkWidget *art_img = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(art_img, 68, 68);
    gtk_style_context_add_class(gtk_widget_get_style_context(art_img), "art-thumb");
    if (idx < 25 && t->artwork && t->artwork[0])
        load_thumb_into(art_img, t->artwork);
    gtk_box_pack_start(GTK_BOX(row_box), art_img, FALSE, FALSE, 0);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(vbox, TRUE);

    GtkWidget *title = gtk_label_new(t->title);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "track-title");

    int secs = (int)(t->duration_ms / 1000);
    char *sub_txt = g_strdup_printf("%s  •  %d:%02d",
        (t->artist && t->artist[0]) ? t->artist : "Unknown Artist",
        secs / 60, secs % 60);
    GtkWidget *sub = gtk_label_new(sub_txt);
    g_free(sub_txt);
    gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "track-sub");

    gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);

    GtkWidget *more_btn = gtk_button_new_with_label("⋯");
    gtk_style_context_add_class(gtk_widget_get_style_context(more_btn), "more-btn");
    g_object_set_data(G_OBJECT(more_btn), "pl-idx", GINT_TO_POINTER(idx));
    g_object_set_data(G_OBJECT(more_btn), "allow-rm", GINT_TO_POINTER(allow_pl_remove));
    g_signal_connect(more_btn, "clicked", G_CALLBACK(on_track_more_clicked), t);
    gtk_box_pack_end(GTK_BOX(row_box), more_btn, FALSE, FALSE, 0);

    int liked = mono_linux_is_liked(g_app.core, t->id);
    GtkWidget *like_btn = gtk_button_new_with_label(liked ? "♥" : "♡");
    gtk_style_context_add_class(gtk_widget_get_style_context(like_btn), liked ? "like-active" : "like-btn");
    g_signal_connect(like_btn, "clicked", G_CALLBACK(on_like_clicked), t);
    gtk_box_pack_end(GTK_BOX(row_box), like_btn, FALSE, FALSE, 0);

    gtk_container_add(GTK_CONTAINER(list_box), row_box);
}

static void add_album_row(GtkWidget *list_box, AlbumItem *a) {
    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(row_box, 12);
    gtk_widget_set_margin_end(row_box, 12);
    gtk_widget_set_margin_top(row_box, 10);
    gtk_widget_set_margin_bottom(row_box, 10);

    RowAction *ra = g_new0(RowAction, 1);
    ra->kind = ROW_ALBUM;
    ra->id = g_strdup(a->id);
    ra->title = g_strdup(a->title);
    g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(vbox, TRUE);
    GtkWidget *title = gtk_label_new(a->title);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "track-title");

    char *sub_txt = g_strdup_printf("%s  •  %s%s%s",
        (a->artist && a->artist[0]) ? a->artist : "Album",
        (a->kind && a->kind[0]) ? a->kind : "Album",
        (a->year && a->year[0]) ? " • " : "",
        (a->year && a->year[0]) ? a->year : "");
    GtkWidget *sub = gtk_label_new(sub_txt);
    g_free(sub_txt);
    gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "track-sub");

    gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);

    GtkWidget *chev = gtk_label_new("›");
    gtk_style_context_add_class(gtk_widget_get_style_context(chev), "big-sub");
    gtk_box_pack_end(GTK_BOX(row_box), chev, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(list_box), row_box);
}

static void add_artist_row(GtkWidget *list_box, ArtistItem *a) {
    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(row_box, 12);
    gtk_widget_set_margin_end(row_box, 12);
    gtk_widget_set_margin_top(row_box, 12);
    gtk_widget_set_margin_bottom(row_box, 12);

    RowAction *ra = g_new0(RowAction, 1);
    ra->kind = ROW_ARTIST;
    ra->id = g_strdup(a->id);
    ra->title = g_strdup(a->name);
    g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

    GtkWidget *title = gtk_label_new(a->name);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "track-title");
    gtk_box_pack_start(GTK_BOX(row_box), title, TRUE, TRUE, 0);

    GtkWidget *chev = gtk_label_new("Artist  ›");
    gtk_style_context_add_class(gtk_widget_get_style_context(chev), "track-sub");
    gtk_box_pack_end(GTK_BOX(row_box), chev, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(list_box), row_box);
}

static void populate_browse_tracks(AppState *app, GPtrArray *arr) {
    clear_container(app->list_box);
    if (app->browse_tracks) g_ptr_array_unref(app->browse_tracks);
    app->browse_tracks = arr;
    if (!arr || arr->len == 0) {
        GtkWidget *lbl = gtk_label_new("No tracks found.");
        gtk_widget_set_margin_top(lbl, 24);
        gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        gtk_widget_show_all(app->list_box);
        return;
    }
    for (guint i = 0; i < arr->len; i++)
        add_track_row(app->list_box, arr, (int)i, (TrackItem*)g_ptr_array_index(arr, i), FALSE);
    gtk_widget_show_all(app->list_box);
}

static void render_search_view(AppState *app) {
    clear_container(app->list_box);
    if (app->search_filter == 0) {
        GPtrArray *arr = app->search_tracks;
        if (!arr || arr->len == 0) {
            GtkWidget *lbl = gtk_label_new("Search tracks, albums, or artists above.");
            gtk_widget_set_margin_top(lbl, 24);
            gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        } else {
            for (guint i = 0; i < arr->len; i++)
                add_track_row(app->list_box, arr, (int)i, (TrackItem*)g_ptr_array_index(arr, i), FALSE);
        }
    } else if (app->search_filter == 1) {
        GPtrArray *arr = app->search_albums;
        if (!arr || arr->len == 0) {
            GtkWidget *lbl = gtk_label_new("No albums found.");
            gtk_widget_set_margin_top(lbl, 24);
            gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        } else {
            for (guint i = 0; i < arr->len; i++)
                add_album_row(app->list_box, (AlbumItem*)g_ptr_array_index(arr, i));
        }
    } else {
        GPtrArray *arr = app->search_artists;
        if (!arr || arr->len == 0) {
            GtkWidget *lbl = gtk_label_new("No artists found.");
            gtk_widget_set_margin_top(lbl, 24);
            gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        } else {
            for (guint i = 0; i < arr->len; i++)
                add_artist_row(app->list_box, (ArtistItem*)g_ptr_array_index(arr, i));
        }
    }
    gtk_widget_show_all(app->list_box);
}

typedef struct {
    GPtrArray *tracks;
    GPtrArray *albums;
    GPtrArray *artists;
    char *status;
} SearchFullResult;

static gboolean on_search_full_done(gpointer data) {
    SearchFullResult *r = (SearchFullResult*)data;
    if (g_app.search_tracks) g_ptr_array_unref(g_app.search_tracks);
    if (g_app.search_albums) g_ptr_array_unref(g_app.search_albums);
    if (g_app.search_artists) g_ptr_array_unref(g_app.search_artists);
    g_app.search_tracks = r->tracks;
    g_app.search_albums = r->albums;
    g_app.search_artists = r->artists;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), r->status);
    g_free(r->status);
    if (g_app.current_tab == 0) render_search_view(&g_app);
    g_free(r);
    return FALSE;
}

static gpointer search_worker(gpointer data) {
    char *query = (char*)data;
    char *json = mono_linux_search_full(g_app.core, query);
    const char *end = json + strlen(json);
    const char *te = NULL, *ae = NULL, *are = NULL;
    const char *ts = json_obj_find_val(json, end, "tracks", &te);
    const char *as = json_obj_find_val(json, end, "albums", &ae);
    const char *ars = json_obj_find_val(json, end, "artists", &are);

    SearchFullResult *r = g_new0(SearchFullResult, 1);
    r->tracks = parse_tracks_array(ts, te);
    r->albums = parse_albums_array(as, ae);
    r->artists = parse_artists_array(ars, are);
    r->status = g_strdup_printf("%uT • %uAl • %uAr", r->tracks->len, r->albums->len, r->artists->len);

    mono_linux_free_str(json);
    g_free(query);
    g_idle_add(on_search_full_done, r);
    return NULL;
}

typedef struct {
    GPtrArray *tracks;
    char *status;
} HomeResult;

static gboolean on_home_done(gpointer data) {
    HomeResult *r = (HomeResult*)data;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), r->status);
    g_free(r->status);
    if (g_app.current_tab == 1) populate_browse_tracks(&g_app, r->tracks);
    else g_ptr_array_unref(r->tracks);
    g_free(r);
    return FALSE;
}

static gpointer home_worker(gpointer data) {
    g_usleep(400000);
    char *json = mono_linux_home_songs(g_app.core);
    GPtrArray *arr = parse_tracks_array(json, NULL);
    mono_linux_free_str(json);
    HomeResult *r = g_new0(HomeResult, 1);
    r->tracks = arr;
    r->status = g_strdup_printf("Discover: %u tracks", arr->len);
    g_idle_add(on_home_done, r);
    return NULL;
}

static void on_dl_remove_clicked(GtkButton *b, gpointer id) {
    if (id) mono_linux_download_remove(g_app.core, (const char*)id);
    render_library_view(&g_app);
}

static void on_dl_retry_clicked(GtkButton *b, gpointer d) {
    mono_linux_download_retry(g_app.core);
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Retrying failed downloads...");
    render_library_view(&g_app);
}

static void render_library_view(AppState *app) {
    char *json = mono_linux_library_overview(app->core);
    const char *end = json + strlen(json);
    const char *ve = NULL;

    clear_container(app->list_box);
    if (app->library_filter == 3) {
        mono_linux_free_str(json);
        load_playlists_tab(app);
        return;
    }
    if (app->library_filter == 0 || app->library_filter == 4) {
        const char *key = (app->library_filter == 0) ? "liked" : "history";
        const char *vs = json_obj_find_val(json, end, key, &ve);
        GPtrArray *arr = parse_tracks_array(vs, ve);
        char *st = g_strdup_printf("%s: %u", (app->library_filter == 0) ? "Liked" : "History", arr->len);
        gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
        g_free(st);
        populate_browse_tracks(app, arr);
    } else if (app->library_filter == 1) {
        const char *vs = json_obj_find_val(json, end, "albums", &ve);
        GPtrArray *arr = parse_albums_array(vs, ve);
        if (app->browse_albums) g_ptr_array_unref(app->browse_albums);
        app->browse_albums = arr;
        char *st = g_strdup_printf("Saved Albums: %u", arr->len);
        gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
        g_free(st);
        if (arr->len == 0) {
            GtkWidget *lbl = gtk_label_new("No saved albums yet.");
            gtk_widget_set_margin_top(lbl, 24);
            gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        } else {
            for (guint i = 0; i < arr->len; i++)
                add_album_row(app->list_box, (AlbumItem*)g_ptr_array_index(arr, i));
        }
        gtk_widget_show_all(app->list_box);
    } else if (app->library_filter == 2) {
        const char *vs = json_obj_find_val(json, end, "artists", &ve);
        GPtrArray *arr = parse_artists_array(vs, ve);
        if (app->browse_artists) g_ptr_array_unref(app->browse_artists);
        app->browse_artists = arr;
        char *st = g_strdup_printf("Followed Artists: %u", arr->len);
        gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
        g_free(st);
        if (arr->len == 0) {
            GtkWidget *lbl = gtk_label_new("No followed artists yet.");
            gtk_widget_set_margin_top(lbl, 24);
            gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        } else {
            for (guint i = 0; i < arr->len; i++)
                add_artist_row(app->list_box, (ArtistItem*)g_ptr_array_index(arr, i));
        }
        gtk_widget_show_all(app->list_box);
    } else {
        char *djson = mono_linux_downloads_list(app->core);
        GPtrArray *arr = parse_tracks_array(djson, NULL);
        if (app->browse_tracks) g_ptr_array_unref(app->browse_tracks);
        app->browse_tracks = arr;
        char *st = g_strdup_printf("Downloads: %u", arr->len);
        gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
        g_free(st);

        GtkWidget *retry_btn = gtk_button_new_with_label("↻ Retry Failed / Refresh");
        gtk_style_context_add_class(gtk_widget_get_style_context(retry_btn), "tab-btn");
        gtk_widget_set_margin_start(retry_btn, 12);
        gtk_widget_set_margin_end(retry_btn, 12);
        gtk_widget_set_margin_top(retry_btn, 8);
        gtk_widget_set_margin_bottom(retry_btn, 4);
        g_signal_connect(retry_btn, "clicked", G_CALLBACK(on_dl_retry_clicked), NULL);
        gtk_container_add(GTK_CONTAINER(app->list_box), retry_btn);

        const char *p = skip_ws(djson);
        if (*p == '[') {
            p++;
            guint idx = 0;
            while (*p && idx < arr->len) {
                p = skip_ws(p);
                if (*p == ']') break;
                if (*p == ',') { p++; continue; }
                const char *end_o = skip_json_val(p);
                if (*p == '{') {
                    TrackItem *t = (TrackItem*)g_ptr_array_index(arr, idx);
                    char *dst = json_obj_get_str(p, end_o, "state");
                    char *by = json_obj_get_str(p, end_o, "bytes");
                    gint64 bytes = g_ascii_strtoll(by, NULL, 10);
                    g_free(by);

                    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                    gtk_widget_set_margin_start(row_box, 12);
                    gtk_widget_set_margin_end(row_box, 8);
                    gtk_widget_set_margin_top(row_box, 10);
                    gtk_widget_set_margin_bottom(row_box, 10);

                    RowAction *ra = g_new0(RowAction, 1);
                    ra->kind = ROW_TRACK;
                    ra->index = (int)idx;
                    ra->track_pool = arr;
                    g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

                    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                    gtk_widget_set_hexpand(vbox, TRUE);
                    GtkWidget *title = gtk_label_new(t->title);
                    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
                    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
                    gtk_style_context_add_class(gtk_widget_get_style_context(title), "track-title");

                    char *sub_txt = g_strdup_printf("%s  •  %s (%.1f MB)",
                        (t->artist && t->artist[0]) ? t->artist : "Unknown",
                        dst, (double)bytes / (1024.0 * 1024.0));
                    GtkWidget *sub = gtk_label_new(sub_txt);
                    g_free(sub_txt);
                    g_free(dst);
                    gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
                    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "track-sub");

                    gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);
                    gtk_box_pack_start(GTK_BOX(vbox), sub, FALSE, FALSE, 0);
                    gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);

                    GtkWidget *rm_btn = gtk_button_new_with_label("✕");
                    gtk_style_context_add_class(gtk_widget_get_style_context(rm_btn), "q-btn");
                    g_signal_connect(rm_btn, "clicked", G_CALLBACK(on_dl_remove_clicked), t->id);
                    gtk_box_pack_end(GTK_BOX(row_box), rm_btn, FALSE, FALSE, 0);
                    gtk_container_add(GTK_CONTAINER(app->list_box), row_box);
                    idx++;
                }
                p = end_o;
            }
        }
        mono_linux_free_str(djson);
        gtk_widget_show_all(app->list_box);
    }
    mono_linux_free_str(json);
}

static void on_delete_playlist_clicked(GtkButton *b, gpointer user_data) {
    const char *pid = (const char*)user_data;
    if (pid) mono_linux_playlist_delete(g_app.core, pid);
    load_playlists_tab(&g_app);
}

static void on_new_playlist_clicked(GtkButton *b, gpointer d) {
    GtkWidget *dlg = gtk_dialog_new_with_buttons(
        "New Playlist", GTK_WINDOW(g_app.window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Cancel", GTK_RESPONSE_CANCEL,
        "Create", GTK_RESPONSE_OK, NULL);
    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Playlist name...");
    gtk_widget_set_margin_start(entry, 12);
    gtk_widget_set_margin_end(entry, 12);
    gtk_widget_set_margin_top(entry, 12);
    gtk_widget_set_margin_bottom(entry, 12);
    gtk_container_add(GTK_CONTAINER(content), entry);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        const char *name = gtk_entry_get_text(GTK_ENTRY(entry));
        if (name && name[0]) {
            char *pid = mono_linux_playlist_create(g_app.core, name);
            mono_linux_free_str(pid);
        }
    }
    gtk_widget_destroy(dlg);
    load_playlists_tab(&g_app);
}

static void on_import_playlist_clicked(GtkButton *b, gpointer d) {
    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        "Import Playlist (CSV, M3U, XSPF, JSPF, XML)",
        GTK_WINDOW(g_app.window), GTK_FILE_CHOOSER_ACTION_OPEN,
        "Cancel", GTK_RESPONSE_CANCEL,
        "Import", GTK_RESPONSE_ACCEPT, NULL);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        char *res = mono_linux_playlist_import(g_app.core, fn);
        const char *end = res + strlen(res);
        char *ok = json_obj_get_str(res, end, "ok");
        char *cnt = json_obj_get_str(res, end, "count");
        char *err = json_obj_get_str(res, end, "error");
        char *st = (strcmp(ok, "true") == 0)
            ? g_strdup_printf("Imported %s tracks", cnt)
            : g_strdup_printf("Import error: %s", err);
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
        g_free(st);
        g_free(ok);
        g_free(cnt);
        g_free(err);
        mono_linux_free_str(res);
        g_free(fn);
        load_playlists_tab(&g_app);
    }
    gtk_widget_destroy(dlg);
}

static void on_detail_export_clicked(GtkButton *b, gpointer d) {
    if (g_app.detail_kind != 3 || !g_app.detail_id) return;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        "Export Playlist (.json or .csv)",
        GTK_WINDOW(g_app.window), GTK_FILE_CHOOSER_ACTION_SAVE,
        "Cancel", GTK_RESPONSE_CANCEL,
        "Export", GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    const char *title = gtk_label_get_text(GTK_LABEL(g_app.detail_title_lbl));
    char *def_name = g_strdup_printf("%s.json", (title && title[0]) ? title : "playlist");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), def_name);
    g_free(def_name);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        char *res = mono_linux_playlist_export(g_app.core, g_app.detail_id, fn);
        const char *end = res + strlen(res);
        char *ok = json_obj_get_str(res, end, "ok");
        char *err = json_obj_get_str(res, end, "error");
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl),
            (strcmp(ok, "true") == 0) ? "Playlist exported" : (err[0] ? err : "Export failed"));
        g_free(ok);
        g_free(err);
        mono_linux_free_str(res);
        g_free(fn);
    }
    gtk_widget_destroy(dlg);
}

static void load_playlists_tab(AppState *app) {
    clear_container(app->list_box);
    char *json = mono_linux_playlists_list(app->core);
    if (app->playlists) g_ptr_array_unref(app->playlists);
    app->playlists = parse_playlists_json(json);
    mono_linux_free_str(json);

    char *st = g_strdup_printf("Playlists: %u", app->playlists->len);
    gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
    g_free(st);

    GtkWidget *act_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(act_row, 12);
    gtk_widget_set_margin_end(act_row, 12);
    gtk_widget_set_margin_top(act_row, 10);
    gtk_widget_set_margin_bottom(act_row, 6);

    GtkWidget *new_btn = gtk_button_new_with_label("+ New Playlist");
    gtk_style_context_add_class(gtk_widget_get_style_context(new_btn), "tab-btn");
    g_signal_connect(new_btn, "clicked", G_CALLBACK(on_new_playlist_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(act_row), new_btn, TRUE, TRUE, 0);

    GtkWidget *imp_btn = gtk_button_new_with_label("Import");
    gtk_style_context_add_class(gtk_widget_get_style_context(imp_btn), "tab-btn");
    g_signal_connect(imp_btn, "clicked", G_CALLBACK(on_import_playlist_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(act_row), imp_btn, FALSE, FALSE, 0);

    gtk_container_add(GTK_CONTAINER(app->list_box), act_row);

    for (guint i = 0; i < app->playlists->len; i++) {
        PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(app->playlists, i);
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_start(row_box, 12);
        gtk_widget_set_margin_end(row_box, 8);
        gtk_widget_set_margin_top(row_box, 10);
        gtk_widget_set_margin_bottom(row_box, 10);

        RowAction *ra = g_new0(RowAction, 1);
        ra->kind = ROW_PLAYLIST;
        ra->index = (int)i;
        g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(vbox, TRUE);
        GtkWidget *title = gtk_label_new(pl->name);
        gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
        gtk_style_context_add_class(gtk_widget_get_style_context(title), "track-title");
        char *sub_txt = g_strdup_printf("%d tracks", pl->count);
        GtkWidget *sub = gtk_label_new(sub_txt);
        g_free(sub_txt);
        gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
        gtk_style_context_add_class(gtk_widget_get_style_context(sub), "track-sub");

        gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(vbox), sub, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);

        GtkWidget *del_btn = gtk_button_new_with_label("🗑");
        gtk_style_context_add_class(gtk_widget_get_style_context(del_btn), "q-btn");
        g_signal_connect(del_btn, "clicked", G_CALLBACK(on_delete_playlist_clicked), pl->id);
        gtk_box_pack_end(GTK_BOX(row_box), del_btn, FALSE, FALSE, 0);

        gtk_container_add(GTK_CONTAINER(app->list_box), row_box);
    }
    gtk_widget_show_all(app->list_box);
}

/* --- Detail View (Album / Artist / Playlist) --- */
typedef struct {
    int kind; /* 1=album, 2=artist */
    char *id;
    char *title;
    char *sub;
    char *raw_json;
    gboolean saved;
    GPtrArray *tracks;
    GPtrArray *albums;
} DetailResult;

static gboolean on_detail_ready(gpointer data) {
    DetailResult *dr = (DetailResult*)data;
    g_free(g_app.detail_id);
    g_free(g_app.detail_raw_json);
    g_app.detail_kind = dr->kind;
    g_app.detail_id = dr->id;
    g_app.detail_raw_json = dr->raw_json;
    g_app.detail_saved = dr->saved;
    if (g_app.detail_tracks) g_ptr_array_unref(g_app.detail_tracks);
    if (g_app.detail_albums) g_ptr_array_unref(g_app.detail_albums);
    g_app.detail_tracks = dr->tracks;
    g_app.detail_albums = dr->albums;

    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), dr->title ? dr->title : "");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), dr->sub ? dr->sub : "");
    gtk_widget_hide(g_app.detail_export_btn);
    if (dr->kind == 1 || dr->kind == 2) {
        gtk_widget_show(g_app.detail_save_btn);
        gtk_button_set_label(GTK_BUTTON(g_app.detail_save_btn), dr->saved ? "★ Saved" : "☆ Save");
    } else {
        gtk_widget_hide(g_app.detail_save_btn);
    }
    gtk_widget_set_sensitive(g_app.detail_play_btn, g_app.detail_tracks && g_app.detail_tracks->len > 0);

    clear_container(g_app.detail_list);
    if (g_app.detail_tracks && g_app.detail_tracks->len > 0) {
        if (dr->kind == 2) add_section_header(g_app.detail_list, "TOP TRACKS");
        for (guint i = 0; i < g_app.detail_tracks->len; i++)
            add_track_row(g_app.detail_list, g_app.detail_tracks, (int)i,
                (TrackItem*)g_ptr_array_index(g_app.detail_tracks, i), FALSE);
    }
    if (g_app.detail_albums && g_app.detail_albums->len > 0) {
        add_section_header(g_app.detail_list, "ALBUMS & SINGLES");
        for (guint i = 0; i < g_app.detail_albums->len; i++)
            add_album_row(g_app.detail_list, (AlbumItem*)g_ptr_array_index(g_app.detail_albums, i));
    }
    gtk_widget_show_all(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    g_free(dr->title);
    g_free(dr->sub);
    g_free(dr);
    return FALSE;
}

static gpointer album_detail_worker(gpointer data) {
    char *id = (char*)data;
    char *json = mono_linux_album_page(g_app.core, id);
    const char *end = json + strlen(json);
    const char *ae = NULL, *te = NULL;
    const char *al = json_obj_find_val(json, end, "album", &ae);
    const char *tr = json_obj_find_val(json, end, "tracks", &te);
    char *saved_s = json_obj_get_str(json, end, "saved");

    DetailResult *dr = g_new0(DetailResult, 1);
    dr->kind = 1;
    dr->id = id;
    dr->saved = (strcmp(saved_s, "true") == 0);
    g_free(saved_s);
    if (al) {
        dr->title = json_obj_get_str(al, ae, "title");
        char *art = json_obj_get_str(al, ae, "artist");
        char *yr = json_obj_get_str(al, ae, "year");
        dr->sub = g_strdup_printf("%s%s%s", art, (yr && yr[0]) ? " • " : "", yr ? yr : "");
        dr->raw_json = json_obj_get_str(al, ae, "raw");
        g_free(art);
        g_free(yr);
    }
    dr->tracks = parse_tracks_array(tr, te);
    mono_linux_free_str(json);
    g_idle_add(on_detail_ready, dr);
    return NULL;
}

static gpointer artist_detail_worker(gpointer data) {
    char *id = (char*)data;
    char *json = mono_linux_artist_page(g_app.core, id);
    const char *end = json + strlen(json);
    const char *are = NULL, *te = NULL, *ae = NULL, *se = NULL;
    const char *ar = json_obj_find_val(json, end, "artist", &are);
    const char *tr = json_obj_find_val(json, end, "top_tracks", &te);
    const char *al = json_obj_find_val(json, end, "albums", &ae);
    const char *sg = json_obj_find_val(json, end, "singles", &se);
    char *saved_s = json_obj_get_str(json, end, "saved");

    DetailResult *dr = g_new0(DetailResult, 1);
    dr->kind = 2;
    dr->id = id;
    dr->saved = (strcmp(saved_s, "true") == 0);
    g_free(saved_s);
    if (ar) {
        dr->title = json_obj_get_str(ar, are, "name");
        dr->sub = g_strdup("Artist");
        dr->raw_json = json_obj_get_str(ar, are, "raw");
    }
    dr->tracks = parse_tracks_array(tr, te);
    dr->albums = parse_albums_array(al, ae);
    GPtrArray *singles = parse_albums_array(sg, se);
    for (guint i = 0; i < singles->len; i++) {
        AlbumItem *a = (AlbumItem*)g_ptr_array_index(singles, i);
        AlbumItem *copy = g_new0(AlbumItem, 1);
        copy->id = g_strdup(a->id);
        copy->title = g_strdup(a->title);
        copy->artist = g_strdup(a->artist);
        copy->year = g_strdup(a->year);
        copy->kind = g_strdup(a->kind);
        copy->raw_json = g_strdup(a->raw_json);
        g_ptr_array_add(dr->albums, copy);
    }
    g_ptr_array_unref(singles);
    mono_linux_free_str(json);
    g_idle_add(on_detail_ready, dr);
    return NULL;
}

static void open_album_detail(const char *album_id, const char *title) {
    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), title ? title : "Album");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Loading...");
    clear_container(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    g_thread_new("mono-album", album_detail_worker, g_strdup(album_id));
}

static void open_artist_detail(const char *artist_id, const char *name) {
    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), name ? name : "Artist");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Loading...");
    clear_container(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    g_thread_new("mono-artist", artist_detail_worker, g_strdup(artist_id));
}

static gpointer podcast_detail_worker(gpointer data) {
    char *id = (char*)data;
    char *json = mono_linux_podcast_show(g_app.core, id);
    const char *end = json + strlen(json);
    const char *te = NULL;
    const char *tr = json_obj_find_val(json, end, "tracks", &te);

    DetailResult *dr = g_new0(DetailResult, 1);
    dr->kind = 3; /* hide Save button */
    dr->id = id;
    dr->title = json_obj_get_str(json, end, "title");
    dr->sub = json_obj_get_str(json, end, "author");
    dr->tracks = parse_tracks_array(tr, te);
    mono_linux_free_str(json);
    g_idle_add(on_detail_ready, dr);
    return NULL;
}

static void open_podcast_detail(const char *show_id, const char *title) {
    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), title ? title : "Podcast");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Loading episodes...");
    gtk_widget_hide(g_app.detail_save_btn);
    clear_container(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    g_thread_new("mono-pod-show", podcast_detail_worker, g_strdup(show_id));
}

typedef struct {
    char *sheet_id;
    char *name;
    char *json;
} UnreleasedArtistRes;

static gboolean on_unreleased_artist_ready(gpointer data) {
    UnreleasedArtistRes *ur = (UnreleasedArtistRes*)data;
    const char *end = ur->json + strlen(ur->json);
    const char *ee = NULL;
    const char *es = json_obj_find_val(ur->json, end, "eras", &ee);

    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), ur->name ? ur->name : "Unreleased");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Unreleased Eras");
    gtk_widget_hide(g_app.detail_save_btn);
    gtk_widget_set_sensitive(g_app.detail_play_btn, FALSE);
    clear_container(g_app.detail_list);

    if (es && *es == '[') {
        const char *p = es + 1;
        while (p < ee && *p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            const char *ve = skip_json_val(p);
            if (*p == '{') {
                char *ename = json_obj_get_str(p, ve, "name");
                char *tl = json_obj_get_str(p, ve, "timeline");
                char *av = json_obj_get_str(p, ve, "available_count");

                GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                gtk_widget_set_margin_start(row_box, 12);
                gtk_widget_set_margin_end(row_box, 12);
                gtk_widget_set_margin_top(row_box, 10);
                gtk_widget_set_margin_bottom(row_box, 10);

                RowAction *ra = g_new0(RowAction, 1);
                ra->kind = ROW_UNRELEASED_ERA;
                ra->id = g_strdup(ur->sheet_id);
                ra->extra = g_strdup(ename);
                g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

                GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                gtk_widget_set_hexpand(vbox, TRUE);
                GtkWidget *t = gtk_label_new(ename);
                gtk_label_set_xalign(GTK_LABEL(t), 0.0f);
                gtk_style_context_add_class(gtk_widget_get_style_context(t), "track-title");
                char *sub = g_strdup_printf("%s%s%s tracks", tl, (tl && tl[0]) ? " • " : "", av);
                GtkWidget *s = gtk_label_new(sub);
                g_free(sub);
                gtk_label_set_xalign(GTK_LABEL(s), 0.0f);
                gtk_style_context_add_class(gtk_widget_get_style_context(s), "track-sub");
                gtk_box_pack_start(GTK_BOX(vbox), t, FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(vbox), s, FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);
                gtk_container_add(GTK_CONTAINER(g_app.detail_list), row_box);
                g_free(ename);
                g_free(tl);
                g_free(av);
            }
            p = ve;
        }
    }
    gtk_widget_show_all(g_app.detail_list);
    mono_linux_free_str(ur->json);
    g_free(ur->sheet_id);
    g_free(ur->name);
    g_free(ur);
    return FALSE;
}

static gpointer unreleased_artist_worker(gpointer data) {
    char *sid = (char*)data;
    char *json = mono_linux_unreleased_artist(g_app.core, sid);
    const char *end = json + strlen(json);
    UnreleasedArtistRes *ur = g_new0(UnreleasedArtistRes, 1);
    ur->sheet_id = sid;
    ur->name = json_obj_get_str(json, end, "name");
    ur->json = json;
    g_idle_add(on_unreleased_artist_ready, ur);
    return NULL;
}

static void open_unreleased_artist_detail(const char *sheet_id, const char *name) {
    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), name ? name : "Unreleased");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Loading eras...");
    clear_container(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    g_thread_new("mono-unr-art", unreleased_artist_worker, g_strdup(sheet_id));
}

typedef struct {
    char *sheet_id;
    char *era;
} UnreleasedProjReq;

static gpointer unreleased_proj_worker(gpointer data) {
    UnreleasedProjReq *req = (UnreleasedProjReq*)data;
    char *json = mono_linux_unreleased_project(g_app.core, req->sheet_id, req->era);
    const char *end = json + strlen(json);
    const char *te = NULL;
    const char *tr = json_obj_find_val(json, end, "tracks", &te);

    DetailResult *dr = g_new0(DetailResult, 1);
    dr->kind = 3;
    dr->id = g_strdup(req->sheet_id);
    dr->title = json_obj_get_str(json, end, "title");
    dr->sub = json_obj_get_str(json, end, "artist");
    dr->tracks = parse_tracks_array(tr, te);
    mono_linux_free_str(json);
    g_free(req->sheet_id);
    g_free(req->era);
    g_free(req);
    g_idle_add(on_detail_ready, dr);
    return NULL;
}

static void open_unreleased_project_detail(const char *sheet_id, const char *era) {
    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), era ? era : "Project");
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), "Loading tracks...");
    clear_container(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
    UnreleasedProjReq *req = g_new0(UnreleasedProjReq, 1);
    req->sheet_id = g_strdup(sheet_id);
    req->era = g_strdup(era);
    g_thread_new("mono-unr-proj", unreleased_proj_worker, req);
}

/* Discover worker for Podcasts & Unreleased */
typedef struct {
    int kind; /* 3=podcasts, 4=unreleased */
    char *json;
} DiscoverExtraRes;

static gboolean on_discover_extra_ready(gpointer data) {
    DiscoverExtraRes *res = (DiscoverExtraRes*)data;
    if (g_app.current_tab == 1 && g_app.discover_filter == res->kind) {
        clear_container(g_app.list_box);
        const char *p = skip_ws(res->json);
        int count = 0;
        if (*p == '[') {
            p++;
            while (*p) {
                p = skip_ws(p);
                if (*p == ']') break;
                if (*p == ',') { p++; continue; }
                const char *ve = skip_json_val(p);
                if (*p == '{') {
                    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                    gtk_widget_set_margin_start(row_box, 12);
                    gtk_widget_set_margin_end(row_box, 12);
                    gtk_widget_set_margin_top(row_box, 10);
                    gtk_widget_set_margin_bottom(row_box, 10);

                    RowAction *ra = g_new0(RowAction, 1);
                    if (res->kind == 3) {
                        char *id = json_obj_get_str(p, ve, "id");
                        char *title = json_obj_get_str(p, ve, "title");
                        char *auth = json_obj_get_str(p, ve, "author");
                        ra->kind = ROW_PODCAST;
                        ra->id = id;
                        ra->title = g_strdup(title);
                        g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

                        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                        gtk_widget_set_hexpand(vbox, TRUE);
                        GtkWidget *tl = gtk_label_new(title);
                        gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
                        gtk_label_set_ellipsize(GTK_LABEL(tl), PANGO_ELLIPSIZE_END);
                        gtk_style_context_add_class(gtk_widget_get_style_context(tl), "track-title");
                        GtkWidget *sl = gtk_label_new(auth);
                        gtk_label_set_xalign(GTK_LABEL(sl), 0.0f);
                        gtk_style_context_add_class(gtk_widget_get_style_context(sl), "track-sub");
                        gtk_box_pack_start(GTK_BOX(vbox), tl, FALSE, FALSE, 0);
                        gtk_box_pack_start(GTK_BOX(vbox), sl, FALSE, FALSE, 0);
                        gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);
                        g_free(title);
                        g_free(auth);
                    } else {
                        char *sid = json_obj_get_str(p, ve, "sheet_id");
                        char *name = json_obj_get_str(p, ve, "name");
                        ra->kind = ROW_UNRELEASED_ARTIST;
                        ra->id = sid;
                        ra->title = g_strdup(name);
                        g_object_set_data_full(G_OBJECT(row_box), "row-action", ra, (GDestroyNotify)row_action_free);

                        GtkWidget *tl = gtk_label_new(name);
                        gtk_label_set_xalign(GTK_LABEL(tl), 0.0f);
                        gtk_style_context_add_class(gtk_widget_get_style_context(tl), "track-title");
                        gtk_box_pack_start(GTK_BOX(row_box), tl, TRUE, TRUE, 0);
                        g_free(name);
                    }
                    gtk_container_add(GTK_CONTAINER(g_app.list_box), row_box);
                    count++;
                }
                p = ve;
            }
        }
        char *st = g_strdup_printf("%s: %d", (res->kind == 3) ? "Podcasts" : "Unreleased", count);
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
        g_free(st);
        gtk_widget_show_all(g_app.list_box);
    }
    mono_linux_free_str(res->json);
    g_free(res);
    return FALSE;
}

static gpointer podcasts_worker(gpointer data) {
    char *q = (char*)data;
    char *json = mono_linux_podcasts_top(g_app.core, q ? q : "");
    g_free(q);
    DiscoverExtraRes *res = g_new0(DiscoverExtraRes, 1);
    res->kind = 3;
    res->json = json;
    g_idle_add(on_discover_extra_ready, res);
    return NULL;
}

static gpointer unreleased_worker(gpointer data) {
    char *json = mono_linux_unreleased_artists(g_app.core);
    DiscoverExtraRes *res = g_new0(DiscoverExtraRes, 1);
    res->kind = 4;
    res->json = json;
    g_idle_add(on_discover_extra_ready, res);
    return NULL;
}

typedef struct {
    int filter;
    char *json;
} DiscoverOverviewRes;

static gboolean on_discover_overview_ready(gpointer data) {
    DiscoverOverviewRes *res = (DiscoverOverviewRes*)data;
    if (g_app.current_tab == 1 && g_app.discover_filter == res->filter) {
        const char *end = res->json + strlen(res->json);
        const char *ve = NULL;
        clear_container(g_app.list_box);

        if (res->filter == 0) {
            const char *vs = json_obj_find_val(res->json, end, "songs", &ve);
            GPtrArray *arr = parse_tracks_array(vs, ve);
            char *st = g_strdup_printf("Discover Songs: %u", arr->len);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
            g_free(st);
            populate_browse_tracks(&g_app, arr);
        } else if (res->filter == 1) {
            const char *vs = json_obj_find_val(res->json, end, "albums", &ve);
            GPtrArray *arr = parse_albums_array(vs, ve);
            if (g_app.browse_albums) g_ptr_array_unref(g_app.browse_albums);
            g_app.browse_albums = arr;
            char *st = g_strdup_printf("Discover Albums: %u", arr->len);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
            g_free(st);
            for (guint i = 0; i < arr->len; i++)
                add_album_row(g_app.list_box, (AlbumItem*)g_ptr_array_index(arr, i));
            gtk_widget_show_all(g_app.list_box);
        } else {
            const char *vs = json_obj_find_val(res->json, end, "artists", &ve);
            GPtrArray *arr = parse_artists_array(vs, ve);
            if (g_app.browse_artists) g_ptr_array_unref(g_app.browse_artists);
            g_app.browse_artists = arr;
            char *st = g_strdup_printf("Discover Artists: %u", arr->len);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
            g_free(st);
            for (guint i = 0; i < arr->len; i++)
                add_artist_row(g_app.list_box, (ArtistItem*)g_ptr_array_index(arr, i));
            gtk_widget_show_all(g_app.list_box);
        }
    }
    mono_linux_free_str(res->json);
    g_free(res);
    return FALSE;
}

static gpointer discover_overview_worker(gpointer data) {
    int filter = GPOINTER_TO_INT(data);
    char *json = mono_linux_home_overview(g_app.core);
    DiscoverOverviewRes *res = g_new0(DiscoverOverviewRes, 1);
    res->filter = filter;
    res->json = json;
    g_idle_add(on_discover_overview_ready, res);
    return NULL;
}

static void load_discover_view(AppState *app) {
    if (app->discover_filter == 3) {
        gtk_label_set_text(GTK_LABEL(app->status_lbl), "Loading Podcasts...");
        g_thread_new("mono-podcasts", podcasts_worker, g_strdup(""));
        return;
    }
    if (app->discover_filter == 4) {
        gtk_label_set_text(GTK_LABEL(app->status_lbl), "Loading Unreleased...");
        g_thread_new("mono-unreleased", unreleased_worker, NULL);
        return;
    }

    gtk_label_set_text(GTK_LABEL(app->status_lbl), "Loading Discover...");
    g_thread_new("mono-disc-ov", discover_overview_worker, GINT_TO_POINTER(app->discover_filter));
}

static void open_playlist_detail(int pl_idx) {
    if (!g_app.playlists || pl_idx < 0 || pl_idx >= (int)g_app.playlists->len) return;
    PlaylistItem *pl = (PlaylistItem*)g_ptr_array_index(g_app.playlists, (guint)pl_idx);
    g_free(g_app.detail_id);
    g_free(g_app.detail_raw_json);
    g_app.detail_kind = 3;
    g_app.detail_id = g_strdup(pl->id);
    g_app.detail_raw_json = NULL;
    if (g_app.detail_tracks) g_ptr_array_unref(g_app.detail_tracks);
    if (g_app.detail_albums) g_ptr_array_unref(g_app.detail_albums);
    g_app.detail_albums = NULL;
    g_app.detail_tracks = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    for (guint i = 0; i < pl->tracks->len; i++)
        g_ptr_array_add(g_app.detail_tracks, track_dup((TrackItem*)g_ptr_array_index(pl->tracks, i)));

    gtk_label_set_text(GTK_LABEL(g_app.detail_title_lbl), pl->name);
    char *sub = g_strdup_printf("Playlist • %u tracks", g_app.detail_tracks->len);
    gtk_label_set_text(GTK_LABEL(g_app.detail_sub_lbl), sub);
    g_free(sub);
    gtk_widget_hide(g_app.detail_save_btn);
    gtk_widget_show(g_app.detail_export_btn);
    gtk_widget_set_sensitive(g_app.detail_play_btn, g_app.detail_tracks->len > 0);

    clear_container(g_app.detail_list);
    for (guint i = 0; i < g_app.detail_tracks->len; i++)
        add_track_row(g_app.detail_list, g_app.detail_tracks, (int)i,
            (TrackItem*)g_ptr_array_index(g_app.detail_tracks, i), TRUE);
    gtk_widget_show_all(g_app.detail_list);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "detail");
}

static void on_detail_save_clicked(GtkButton *b, gpointer d) {
    if (!g_app.detail_raw_json || g_app.detail_raw_json[0] != '{') return;
    int saved = 0;
    if (g_app.detail_kind == 1) saved = mono_linux_toggle_album(g_app.core, g_app.detail_raw_json);
    else if (g_app.detail_kind == 2) saved = mono_linux_toggle_artist(g_app.core, g_app.detail_raw_json);
    g_app.detail_saved = (saved != 0);
    gtk_button_set_label(b, g_app.detail_saved ? "★ Saved" : "☆ Save");
}

static void on_detail_play_all(GtkButton *b, gpointer d) {
    if (g_app.detail_tracks && g_app.detail_tracks->len > 0)
        set_queue_and_play(g_app.detail_tracks, 0);
}

static void on_detail_back(GtkButton *b, gpointer d) {
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "browse");
    if (g_app.current_tab == 2) render_library_view(&g_app);
    else if (g_app.current_tab == 3) load_playlists_tab(&g_app);
}

/* --- Sub-filter bar (Search / Library) --- */
static void rebuild_sub_bar(AppState *app);

static void on_discover_filter_btn(GtkButton *b, gpointer val) {
    g_app.discover_filter = GPOINTER_TO_INT(val);
    rebuild_sub_bar(&g_app);
    load_discover_view(&g_app);
}

static void on_search_filter_btn(GtkButton *b, gpointer val) {
    g_app.search_filter = GPOINTER_TO_INT(val);
    rebuild_sub_bar(&g_app);
    render_search_view(&g_app);
}

static void on_library_filter_btn(GtkButton *b, gpointer val) {
    g_app.library_filter = GPOINTER_TO_INT(val);
    rebuild_sub_bar(&g_app);
    render_library_view(&g_app);
}

static void update_active_tab_ui(AppState *app) {
    int active = (app->current_tab == 1) ? 0 : (app->current_tab == 0 ? 1 : 2);
    for (int i = 0; i < 3; i++) {
        if (!app->tab_btns[i]) continue;
        GtkStyleContext *ctx = gtk_widget_get_style_context(app->tab_btns[i]);
        if (i == active) gtk_style_context_add_class(ctx, "nav-active");
        else gtk_style_context_remove_class(ctx, "nav-active");
    }
}

static void rebuild_sub_bar(AppState *app) {
    update_active_tab_ui(app);
    clear_container(app->sub_bar);
    if (app->current_tab == 0) {
        const char *labels[] = { "Tracks", "Albums", "Artists" };
        for (int i = 0; i < 3; i++) {
            GtkWidget *btn = gtk_button_new_with_label(labels[i]);
            GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
            gtk_style_context_add_class(ctx, "sub-btn");
            if (i == app->search_filter) gtk_style_context_add_class(ctx, "sub-active");
            g_signal_connect(btn, "clicked", G_CALLBACK(on_search_filter_btn), GINT_TO_POINTER(i));
            gtk_box_pack_start(GTK_BOX(app->sub_bar), btn, TRUE, TRUE, 0);
        }
        gtk_widget_show_all(app->sub_bar);
    } else if (app->current_tab == 1) {
        const char *labels[] = { "Songs", "Albums", "Artists", "Podcasts", "Unreleased" };
        for (int i = 0; i < 5; i++) {
            GtkWidget *btn = gtk_button_new_with_label(labels[i]);
            GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
            gtk_style_context_add_class(ctx, "sub-btn");
            if (i == app->discover_filter) gtk_style_context_add_class(ctx, "sub-active");
            g_signal_connect(btn, "clicked", G_CALLBACK(on_discover_filter_btn), GINT_TO_POINTER(i));
            gtk_box_pack_start(GTK_BOX(app->sub_bar), btn, TRUE, TRUE, 0);
        }
        gtk_widget_show_all(app->sub_bar);
    } else if (app->current_tab == 2) {
        const char *labels[] = { "Liked", "Albums", "Artists", "Playlists", "History", "Downloads" };
        for (int i = 0; i < 6; i++) {
            GtkWidget *btn = gtk_button_new_with_label(labels[i]);
            GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
            gtk_style_context_add_class(ctx, "sub-btn");
            if (i == app->library_filter) gtk_style_context_add_class(ctx, "sub-active");
            g_signal_connect(btn, "clicked", G_CALLBACK(on_library_filter_btn), GINT_TO_POINTER(i));
            gtk_box_pack_start(GTK_BOX(app->sub_bar), btn, TRUE, TRUE, 0);
        }
        gtk_widget_show_all(app->sub_bar);
    } else {
        gtk_widget_hide(app->sub_bar);
    }
}

/* --- Queue UI --- */
static void on_queue_row_clicked(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    int idx = gtk_list_box_row_get_index(row);
    play_queue_at(&g_app, idx);
}

static void on_queue_remove_clicked(GtkButton *btn, gpointer user_data) {
    int idx = GPOINTER_TO_INT(user_data);
    if (!g_app.queue || idx < 0 || idx >= (int)g_app.queue->len) return;
    g_ptr_array_remove_index(g_app.queue, (guint)idx);
    if (idx < g_app.queue_idx) g_app.queue_idx--;
    else if (idx == g_app.queue_idx) g_app.queue_idx = -1;
    refresh_queue_ui(&g_app);
}

static void on_queue_clear(GtkButton *btn, gpointer d) {
    if (g_app.queue) {
        g_ptr_array_unref(g_app.queue);
        g_app.queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    }
    g_app.queue_idx = -1;
    refresh_queue_ui(&g_app);
}

static void refresh_queue_ui(AppState *app) {
    clear_container(app->queue_list);
    guint len = app->queue ? app->queue->len : 0;
    char *hdr = g_strdup_printf("Queue (%u tracks)", len);
    gtk_label_set_text(GTK_LABEL(app->queue_hdr_lbl), hdr);
    g_free(hdr);

    if (len == 0) {
        GtkWidget *lbl = gtk_label_new("Queue is empty.");
        gtk_widget_set_margin_top(lbl, 24);
        gtk_container_add(GTK_CONTAINER(app->queue_list), lbl);
        gtk_widget_show_all(app->queue_list);
        return;
    }

    for (guint i = 0; i < len; i++) {
        TrackItem *t = (TrackItem*)g_ptr_array_index(app->queue, i);
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_start(row_box, 12);
        gtk_widget_set_margin_end(row_box, 8);
        gtk_widget_set_margin_top(row_box, 8);
        gtk_widget_set_margin_bottom(row_box, 8);

        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(vbox, TRUE);
        char *t_str = ((int)i == app->queue_idx) ? g_strdup_printf("▶  %s", t->title) : g_strdup(t->title);
        GtkWidget *title = gtk_label_new(t_str);
        g_free(t_str);
        gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_style_context_add_class(gtk_widget_get_style_context(title),
            ((int)i == app->queue_idx) ? "queue-active" : "track-title");

        GtkWidget *sub = gtk_label_new((t->artist && t->artist[0]) ? t->artist : "Unknown Artist");
        gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(sub), PANGO_ELLIPSIZE_END);
        gtk_style_context_add_class(gtk_widget_get_style_context(sub), "track-sub");

        gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(vbox), sub, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(row_box), vbox, TRUE, TRUE, 0);

        GtkWidget *rm_btn = gtk_button_new_with_label("✕");
        gtk_style_context_add_class(gtk_widget_get_style_context(rm_btn), "q-btn");
        g_signal_connect(rm_btn, "clicked", G_CALLBACK(on_queue_remove_clicked), GINT_TO_POINTER((int)i));
        gtk_box_pack_end(GTK_BOX(row_box), rm_btn, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(app->queue_list), row_box);
    }
    gtk_widget_show_all(app->queue_list);
}

/* --- Lyrics --- */
typedef struct {
    guint seq;
    char *source;
    gboolean instrumental;
    gboolean synced;
    GPtrArray *lines;
} LyricsResult;

static void on_lyric_row_clicked(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    if (!g_app.lyrics_synced || !g_app.lyrics_lines) return;
    int idx = gtk_list_box_row_get_index(row);
    if (idx < 0 || idx >= (int)g_app.lyrics_lines->len) return;
    LyricItem *li = (LyricItem*)g_ptr_array_index(g_app.lyrics_lines, (guint)idx);
    if (li->time_ms >= 0 && g_app.playbin) {
        gst_element_seek_simple(g_app.playbin, GST_FORMAT_TIME,
            GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, li->time_ms * GST_MSECOND);
    }
}

static gboolean on_lyrics_ready(gpointer data) {
    LyricsResult *lr = (LyricsResult*)data;
    if (lr->seq == g_app.play_seq) {
        clear_container(g_app.lyrics_list);
        if (g_app.lyrics_lines) g_ptr_array_unref(g_app.lyrics_lines);
        g_app.lyrics_lines = lr->lines;
        lr->lines = NULL;
        g_app.active_lyric_idx = -1;
        g_app.lyrics_synced = lr->synced;

        if (lr->instrumental) {
            gtk_label_set_text(GTK_LABEL(g_app.lyrics_hdr_lbl), "Instrumental");
        } else if (g_app.lyrics_lines && g_app.lyrics_lines->len > 0) {
            char *h = g_strdup_printf("%s%s%s",
                lr->synced ? "Synced Lyrics" : "Lyrics",
                (lr->source && lr->source[0]) ? " • " : "",
                (lr->source && lr->source[0]) ? lr->source : "");
            gtk_label_set_text(GTK_LABEL(g_app.lyrics_hdr_lbl), h);
            g_free(h);
        } else {
            gtk_label_set_text(GTK_LABEL(g_app.lyrics_hdr_lbl), "No lyrics available");
        }

        if (g_app.lyrics_lines) {
            for (guint i = 0; i < g_app.lyrics_lines->len; i++) {
                LyricItem *li = (LyricItem*)g_ptr_array_index(g_app.lyrics_lines, i);
                GtkWidget *lbl = gtk_label_new(li->text);
                gtk_label_set_line_wrap(GTK_LABEL(lbl), TRUE);
                gtk_label_set_xalign(GTK_LABEL(lbl), 0.5f);
                gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
                gtk_widget_set_margin_start(lbl, 18);
                gtk_widget_set_margin_end(lbl, 18);
                gtk_widget_set_margin_top(lbl, 10);
                gtk_widget_set_margin_bottom(lbl, 10);
                gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "lyric-line");
                gtk_container_add(GTK_CONTAINER(g_app.lyrics_list), lbl);
                li->lbl = lbl;
                li->row = gtk_widget_get_parent(lbl);
            }
            gtk_widget_show_all(g_app.lyrics_list);
        }
    }
    if (lr->lines) g_ptr_array_unref(lr->lines);
    g_free(lr->source);
    g_free(lr);
    return FALSE;
}

typedef struct {
    guint seq;
    char *raw_json;
} LyricsReq;

static gpointer lyrics_worker(gpointer data) {
    LyricsReq *req = (LyricsReq*)data;
    char *json = mono_linux_fetch_lyrics(g_app.core, req->raw_json);
    const char *end = json + strlen(json);

    LyricsResult *lr = g_new0(LyricsResult, 1);
    lr->seq = req->seq;
    lr->source = json_obj_get_str(json, end, "source");
    char *inst = json_obj_get_str(json, end, "instrumental");
    lr->instrumental = (strcmp(inst, "true") == 0);
    g_free(inst);
    lr->lines = g_ptr_array_new_with_free_func((GDestroyNotify)lyric_free);

    const char *arr_end = NULL;
    const char *arr = json_obj_find_val(json, end, "synced", &arr_end);
    if (arr && *arr == '[') {
        const char *p = arr + 1;
        while (p < arr_end && *p) {
            p = skip_ws(p);
            if (*p == ']' || !*p) break;
            if (*p == ',') { p++; continue; }
            const char *ve = skip_json_val(p);
            if (*p == '{') {
                char *tms = json_obj_get_str(p, ve, "time_ms");
                char *txt = json_obj_get_str(p, ve, "text");
                if (txt && txt[0]) {
                    LyricItem *li = g_new0(LyricItem, 1);
                    li->time_ms = g_ascii_strtoll(tms, NULL, 10);
                    li->text = txt;
                    g_ptr_array_add(lr->lines, li);
                } else {
                    g_free(txt);
                }
                g_free(tms);
            }
            p = ve;
        }
        if (lr->lines->len > 0) lr->synced = TRUE;
    }

    if (lr->lines->len == 0) {
        char *plain = json_obj_get_str(json, end, "plain");
        if (plain && plain[0]) {
            char **split = g_strsplit(plain, "\n", -1);
            for (int i = 0; split[i]; i++) {
                if (split[i][0]) {
                    LyricItem *li = g_new0(LyricItem, 1);
                    li->time_ms = -1;
                    li->text = g_strdup(split[i]);
                    g_ptr_array_add(lr->lines, li);
                }
            }
            g_strfreev(split);
        }
        g_free(plain);
    }

    mono_linux_free_str(json);
    g_free(req->raw_json);
    g_free(req);
    g_idle_add(on_lyrics_ready, lr);
    return NULL;
}

/* --- Stream resolution & playback --- */
typedef struct {
    guint seq;
    char *url;
    char *format;
    char *err;
    uint8_t *art_bytes;
    size_t art_len;
} StreamResult;

static gboolean on_stream_ready(gpointer data) {
    StreamResult *sr = (StreamResult*)data;
    if (sr->seq == g_app.play_seq) {
        if (sr->art_bytes && sr->art_len > 0) {
            GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
            if (gdk_pixbuf_loader_write(loader, sr->art_bytes, sr->art_len, NULL)) {
                gdk_pixbuf_loader_close(loader, NULL);
                GdkPixbuf *pb = gdk_pixbuf_loader_get_pixbuf(loader);
                if (pb) {
                    GdkPixbuf *small_raw = gdk_pixbuf_scale_simple(pb, 76, 76, GDK_INTERP_BILINEAR);
                    GdkPixbuf *small = round_pixbuf(small_raw, 14);
                    g_object_unref(small_raw);
                    if (small) {
                        gtk_image_set_from_pixbuf(GTK_IMAGE(g_app.art_img), small);
                        g_object_unref(small);
                    }

                    GdkPixbuf *big_raw = gdk_pixbuf_scale_simple(pb, 520, 520, GDK_INTERP_BILINEAR);
                    GdkPixbuf *big = round_pixbuf(big_raw, 28);
                    g_object_unref(big_raw);
                    if (big) {
                        gtk_image_set_from_pixbuf(GTK_IMAGE(g_app.np_big_art), big);
                        g_object_unref(big);
                    }

                    if (g_app.np_bg_css) {
                        GdkPixbuf *tiny = gdk_pixbuf_scale_simple(pb, 8, 8, GDK_INTERP_BILINEAR);
                        if (tiny) {
                            const guchar *px = gdk_pixbuf_get_pixels(tiny);
                            int nc = gdk_pixbuf_get_n_channels(tiny);
                            int rs = gdk_pixbuf_get_rowstride(tiny);
                            long r = 0, g = 0, b = 0;
                            for (int y = 0; y < 8; y++) {
                                for (int x = 0; x < 8; x++) {
                                    const guchar *p = px + y * rs + x * nc;
                                    r += p[0]; g += p[1]; b += p[2];
                                }
                            }
                            r = (r / 64) * 38 / 100;
                            g = (g / 64) * 38 / 100;
                            b = (b / 64) * 38 / 100;
                            char *css = g_strdup_printf(
                                ".np-page { background: linear-gradient(to bottom, rgb(%ld,%ld,%ld), #000000 68%%); }",
                                r, g, b);
                            gtk_css_provider_load_from_data(g_app.np_bg_css, css, -1, NULL);
                            g_free(css);
                            g_object_unref(tiny);
                        }
                    }
                }
            }
            g_object_unref(loader);
        }
        if (sr->url && sr->url[0]) {
            gst_element_set_state(g_app.playbin, GST_STATE_NULL);
            g_object_set(g_app.playbin, "uri", sr->url, NULL);
            gst_element_set_state(g_app.playbin, GST_STATE_PLAYING);
            g_app.is_playing = TRUE;
            if (g_app.queue && g_app.queue_idx >= 0 && g_app.queue_idx < (int)g_app.queue->len) {
                TrackItem *ct = (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx);
                if (ct && ct->raw_json && ct->raw_json[0] == '{')
                    mono_linux_scrobble_playback(g_app.core, ct->raw_json, 1);
            }
            set_btn_icon(g_app.play_btn, "media-playback-pause-symbolic", 24);
            set_btn_icon(g_app.np_play_btn, "media-playback-pause-symbolic", 32);
            mpris_emit_changed();
            char *st = g_strdup_printf("Playing (%s • %s)",
                (sr->format && sr->format[0]) ? sr->format : "stream",
                QUALITY_LABELS[g_app.quality_idx]);
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
            g_free(st);
        } else {
            char *st = g_strdup_printf("Stream error: %s", sr->err ? sr->err : "unavailable");
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), st);
            g_free(st);
        }
    }
    if (sr->art_bytes) mono_linux_free_bytes(sr->art_bytes, sr->art_len);
    g_free(sr->url);
    g_free(sr->format);
    g_free(sr->err);
    g_free(sr);
    return FALSE;
}

typedef struct {
    guint seq;
    char *track_id;
    char *artwork;
    char *quality;
} StreamReq;

static gpointer stream_worker(gpointer data) {
    StreamReq *req = (StreamReq*)data;
    char *json = mono_linux_resolve_stream(g_app.core, req->track_id, req->quality);
    const char *end = json + strlen(json);
    StreamResult *sr = g_new0(StreamResult, 1);
    sr->seq = req->seq;
    sr->url = json_obj_get_str(json, end, "url");
    sr->format = json_obj_get_str(json, end, "format");
    sr->err = json_obj_get_str(json, end, "error");
    mono_linux_free_str(json);

    if (req->artwork && strncmp(req->artwork, "http", 4) == 0)
        sr->art_bytes = mono_linux_fetch_url(req->artwork, &sr->art_len);

    g_free(req->track_id);
    g_free(req->artwork);
    g_free(req->quality);
    g_free(req);
    g_idle_add(on_stream_ready, sr);
    return NULL;
}

static void play_queue_at(AppState *app, int idx) {
    if (!app->queue || idx < 0 || idx >= (int)app->queue->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(app->queue, idx);
    app->queue_idx = idx;
    app->play_seq++;

    if (t->raw_json && t->raw_json[0] == '{')
        mono_linux_record_play(app->core, t->raw_json);

    const char *artist = (t->artist && t->artist[0]) ? t->artist : "Unknown Artist";
    const char *album = (t->album && t->album[0]) ? t->album : "";

    gtk_label_set_text(GTK_LABEL(app->np_title), t->title);
    gtk_label_set_text(GTK_LABEL(app->np_artist), artist);
    gtk_label_set_text(GTK_LABEL(app->np_big_title), t->title);
    gtk_label_set_text(GTK_LABEL(app->np_big_artist), artist);
    gtk_label_set_text(GTK_LABEL(app->np_big_album), album);
    gtk_label_set_text(GTK_LABEL(app->status_lbl), "Resolving stream...");
    gtk_label_set_text(GTK_LABEL(app->lyrics_hdr_lbl), "Loading lyrics...");
    clear_container(app->lyrics_list);
    update_np_like_btn(app);
    refresh_queue_ui(app);

    StreamReq *req = g_new0(StreamReq, 1);
    req->seq = app->play_seq;
    req->track_id = g_strdup(t->id);
    req->artwork = g_strdup(t->artwork);
    req->quality = g_strdup(QUALITY_PARAMS[app->quality_idx]);
    g_thread_new("mono-stream", stream_worker, req);

    if (t->raw_json && t->raw_json[0] == '{') {
        LyricsReq *lr = g_new0(LyricsReq, 1);
        lr->seq = app->play_seq;
        lr->raw_json = g_strdup(t->raw_json);
        g_thread_new("mono-lyrics", lyrics_worker, lr);
    }
}

static void on_search_trigger(GtkWidget *w, gpointer user_data) {
    const char *q = gtk_entry_get_text(GTK_ENTRY(g_app.search_entry));
    if (!q || !*q) return;
    g_app.current_tab = 0;
    rebuild_sub_bar(&g_app);
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Searching...");
    g_thread_new("mono-search", search_worker, g_strdup(q));
}

static void on_tab_search(GtkButton *b, gpointer d) {
    g_app.current_tab = 0;
    gtk_widget_show(g_app.search_box);
    rebuild_sub_bar(&g_app);
    render_search_view(&g_app);
}
static void on_tab_home(GtkButton *b, gpointer d) {
    g_app.current_tab = 1;
    gtk_widget_hide(g_app.search_box);
    rebuild_sub_bar(&g_app);
    load_discover_view(&g_app);
}
static void on_tab_library(GtkButton *b, gpointer d) {
    g_app.current_tab = 2;
    gtk_widget_hide(g_app.search_box);
    rebuild_sub_bar(&g_app);
    render_library_view(&g_app);
}
static void on_tab_playlists(GtkButton *b, gpointer d) {
    g_app.current_tab = 3;
    gtk_widget_hide(g_app.search_box);
    rebuild_sub_bar(&g_app);
    load_playlists_tab(&g_app);
}

static void on_quality_cycle(GtkButton *b, gpointer d) {
    g_app.quality_idx = (g_app.quality_idx + 1) % 3;
    save_quality_pref(&g_app);
    update_quality_ui(&g_app);
}

static void on_open_np(GtkButton *b, gpointer d) {
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "now_playing");
}
static void on_close_np(GtkButton *b, gpointer d) {
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "browse");
}
static void on_np_subtab(GtkButton *b, gpointer name) {
    const char *n = (const char*)name;
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.np_stack), n);
    int idx = (strcmp(n, "player") == 0) ? 0 : (strcmp(n, "lyrics") == 0 ? 1 : 2);
    for (int i = 0; i < 3; i++) {
        if (!g_app.np_dock_btns[i]) continue;
        GtkStyleContext *ctx = gtk_widget_get_style_context(g_app.np_dock_btns[i]);
        if (i == idx) gtk_style_context_add_class(ctx, "sub-active");
        else gtk_style_context_remove_class(ctx, "sub-active");
    }
}

static void on_extras_subtab(GtkButton *b, gpointer name);

static void on_np_open_eq(GtkButton *b, gpointer d) {
    on_open_extras(NULL, NULL);
    on_extras_subtab(NULL, (gpointer)"eq");
}

static void on_np_more_clicked(GtkButton *btn, gpointer d) {
    GtkWidget *pop = gtk_popover_new(GTK_WIDGET(btn));
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);

    GtkWidget *b_p = gtk_button_new_with_label("♫  Add to Playlist");
    GtkWidget *b_d = gtk_button_new_with_label("⬇  Download Offline");
    GtkWidget *b_r = gtk_button_new_with_label("◎  Start Radio");
    GtkWidget *b_e = gtk_button_new_with_label("⚙  Equalizer");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_p), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_d), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_r), "pop-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_e), "pop-btn");
    g_signal_connect(b_p, "clicked", G_CALLBACK(on_np_add_pl_clicked), NULL);
    g_signal_connect(b_p, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_d, "clicked", G_CALLBACK(on_np_dl_clicked), NULL);
    g_signal_connect(b_d, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_r, "clicked", G_CALLBACK(on_np_radio_clicked), NULL);
    g_signal_connect(b_r, "clicked", G_CALLBACK(on_pop_action), pop);
    g_signal_connect(b_e, "clicked", G_CALLBACK(on_np_open_eq), NULL);
    g_signal_connect(b_e, "clicked", G_CALLBACK(on_pop_action), pop);

    gtk_box_pack_start(GTK_BOX(box), b_p, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_r, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), b_e, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(pop), box);
    gtk_widget_show_all(box);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void on_play_pause(GtkButton *b, gpointer d) {
    TrackItem *ct = (g_app.queue && g_app.queue_idx >= 0 && g_app.queue_idx < (int)g_app.queue->len)
        ? (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx) : NULL;
    if (g_app.is_playing) {
        gst_element_set_state(g_app.playbin, GST_STATE_PAUSED);
        g_app.is_playing = FALSE;
        set_btn_icon(g_app.play_btn, "media-playback-start-symbolic", 24);
        set_btn_icon(g_app.np_play_btn, "media-playback-start-symbolic", 32);
        if (ct && ct->raw_json) mono_linux_scrobble_playback(g_app.core, ct->raw_json, 0);
    } else if (g_app.queue_idx >= 0) {
        gst_element_set_state(g_app.playbin, GST_STATE_PLAYING);
        g_app.is_playing = TRUE;
        set_btn_icon(g_app.play_btn, "media-playback-pause-symbolic", 24);
        set_btn_icon(g_app.np_play_btn, "media-playback-pause-symbolic", 32);
        if (ct && ct->raw_json) mono_linux_scrobble_playback(g_app.core, ct->raw_json, 1);
    }
    mpris_emit_changed();
}

static void on_shuffle_toggle(GtkButton *b, gpointer d) {
    g_app.shuffle = !g_app.shuffle;
    GtkStyleContext *ctx = gtk_widget_get_style_context(GTK_WIDGET(b));
    if (g_app.shuffle) gtk_style_context_add_class(ctx, "ctrl-active");
    else gtk_style_context_remove_class(ctx, "ctrl-active");
}

static void on_repeat_toggle(GtkButton *b, gpointer d) {
    g_app.repeat_mode = (g_app.repeat_mode + 1) % 3;
    GtkStyleContext *ctx = gtk_widget_get_style_context(GTK_WIDGET(b));
    if (g_app.repeat_mode == 0) {
        gtk_button_set_label(b, "↻");
        gtk_style_context_remove_class(ctx, "ctrl-active");
    } else if (g_app.repeat_mode == 1) {
        gtk_button_set_label(b, "↻ All");
        gtk_style_context_add_class(ctx, "ctrl-active");
    } else {
        gtk_button_set_label(b, "↻ 1");
        gtk_style_context_add_class(ctx, "ctrl-active");
    }
}

static void on_prev(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue->len == 0) return;
    if (g_app.queue_idx > 0) play_queue_at(&g_app, g_app.queue_idx - 1);
    else if (g_app.repeat_mode == 1) play_queue_at(&g_app, (int)g_app.queue->len - 1);
}

static void on_next(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue->len == 0) return;
    if (g_app.shuffle && g_app.queue->len > 1) {
        int next = g_app.queue_idx;
        while (next == g_app.queue_idx)
            next = (int)g_random_int_range(0, (gint32)g_app.queue->len);
        play_queue_at(&g_app, next);
    } else if (g_app.queue_idx + 1 < (int)g_app.queue->len) {
        play_queue_at(&g_app, g_app.queue_idx + 1);
    } else if (g_app.repeat_mode == 1) {
        play_queue_at(&g_app, 0);
    }
}

static gboolean on_seek_change(GtkRange *range, GtkScrollType scroll, gdouble val, gpointer d) {
    gint64 dur = 0;
    if (gst_element_query_duration(g_app.playbin, GST_FORMAT_TIME, &dur) && dur > 0) {
        gint64 target = (gint64)(val * (double)dur);
        gst_element_seek_simple(g_app.playbin, GST_FORMAT_TIME,
            GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, target);
    }
    return FALSE;
}

static void update_synced_lyrics(gint64 pos_ms) {
    if (!g_app.lyrics_synced || !g_app.lyrics_lines || g_app.lyrics_lines->len == 0) return;
    int match = -1;
    for (guint i = 0; i < g_app.lyrics_lines->len; i++) {
        LyricItem *li = (LyricItem*)g_ptr_array_index(g_app.lyrics_lines, i);
        if (li->time_ms <= pos_ms + 150) match = (int)i;
        else break;
    }
    if (match == g_app.active_lyric_idx) return;

    if (g_app.active_lyric_idx >= 0 && g_app.active_lyric_idx < (int)g_app.lyrics_lines->len) {
        LyricItem *prev = (LyricItem*)g_ptr_array_index(g_app.lyrics_lines, (guint)g_app.active_lyric_idx);
        if (prev->lbl) gtk_style_context_remove_class(gtk_widget_get_style_context(prev->lbl), "lyric-active");
    }
    g_app.active_lyric_idx = match;
    if (match >= 0) {
        LyricItem *cur = (LyricItem*)g_ptr_array_index(g_app.lyrics_lines, (guint)match);
        if (cur->lbl) {
            gtk_style_context_add_class(gtk_widget_get_style_context(cur->lbl), "lyric-active");
            GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_app.lyrics_scroll));
            if (vadj && cur->row) {
                GtkAllocation alloc;
                gtk_widget_get_allocation(cur->row, &alloc);
                double page = gtk_adjustment_get_page_size(vadj);
                double target = (double)alloc.y - page * 0.4;
                if (target < 0) target = 0;
                gtk_adjustment_set_value(vadj, target);
            }
        }
    }
}

static gboolean on_tick(gpointer d) {
    if (g_app.playbin && g_app.is_playing) {
        gint64 pos = 0, dur = 0;
        if (gst_element_query_position(g_app.playbin, GST_FORMAT_TIME, &pos) &&
            gst_element_query_duration(g_app.playbin, GST_FORMAT_TIME, &dur) && dur > 0) {
            double frac = (double)pos / (double)dur;
            gtk_range_set_value(GTK_RANGE(g_app.progress_scale), frac);
            gtk_range_set_value(GTK_RANGE(g_app.np_progress_scale), frac);
            int ps = (int)(pos / GST_SECOND), ds = (int)(dur / GST_SECOND);
            char buf[32], cbuf[16], tbuf[16];
            snprintf(buf, sizeof(buf), "%d:%02d / %d:%02d", ps / 60, ps % 60, ds / 60, ds % 60);
            snprintf(cbuf, sizeof(cbuf), "%d:%02d", ps / 60, ps % 60);
            snprintf(tbuf, sizeof(tbuf), "%d:%02d", ds / 60, ds % 60);
            gtk_label_set_text(GTK_LABEL(g_app.time_lbl), buf);
            gtk_label_set_text(GTK_LABEL(g_app.np_time_lbl), cbuf);
            if (g_app.np_time_tot) gtk_label_set_text(GTK_LABEL(g_app.np_time_tot), tbuf);
            update_synced_lyrics(pos / GST_MSECOND);
        }
    }
    return TRUE;
}

static gboolean on_gst_bus(GstBus *bus, GstMessage *msg, gpointer d) {
    if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
        if (g_app.repeat_mode == 2) {
            gst_element_seek_simple(g_app.playbin, GST_FORMAT_TIME,
                GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, 0);
        } else {
            on_next(NULL, NULL);
        }
    } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        GError *err = NULL;
        gst_message_parse_error(msg, &err, NULL);
        if (err) {
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), err->message);
            g_error_free(err);
        }
        g_app.is_playing = FALSE;
        set_btn_icon(g_app.play_btn, "media-playback-start-symbolic", 24);
        set_btn_icon(g_app.np_play_btn, "media-playback-start-symbolic", 32);
    }
    return TRUE;
}

static void apply_css(void) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, .mono-bg { background-color: #000000; color: #f5f5f5; }"
        "button { background-image: none; box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; outline-style: none; border: none; }"
        "button:active { opacity: 0.78; }"
        "headerbar, .mono-top { background-color: #000000; border-bottom: 1px solid #161616; }"
        ".mono-title { font-size: 26px; font-weight: 900; letter-spacing: 0.5px; color: #ffffff; }"
        ".tab-btn { background-color: #1c1c1e; color: #e5e5ea; border-radius: 999px; padding: 11px 16px; font-size: 16px; font-weight: 600; }"
        ".sub-btn { background-color: #18181a; color: #a1a1aa; border-radius: 999px; padding: 9px 16px; font-size: 14px; font-weight: 600; }"
        ".sub-active { background-color: #ffffff; color: #000000; font-weight: 700; }"
        ".qual-btn { background-color: #1c1c1e; color: #ffffff; border-radius: 999px; padding: 8px 14px; font-size: 14px; font-weight: 700; }"
        ".section-hdr { font-size: 13px; font-weight: 800; letter-spacing: 1px; color: #9c9c9c; }"
        "entry { background-image: none; box-shadow: none; background-color: #161618; color: #ffffff; border: 1px solid #26262a; border-radius: 16px; padding: 12px 16px; font-size: 18px; }"
        "entry:focus { border-color: #ffffff; }"
        "list, row { background-color: #000000; border-bottom: 1px solid #121214; }"
        "row:selected { background-color: #161618; }"
        ".art-thumb { border-radius: 12px; background-color: #141416; }"
        ".track-title { font-size: 19px; font-weight: 600; color: #ffffff; }"
        ".queue-active { font-size: 19px; font-weight: 800; color: #ffffff; }"
        ".track-sub { font-size: 15px; color: #8e8e93; }"
        ".big-title { font-size: 26px; font-weight: 800; color: #ffffff; }"
        ".big-sub { font-size: 19px; font-weight: 600; color: #b8b8be; }"
        ".like-btn { background-color: transparent; color: #8e8e93; border-radius: 999px; font-size: 24px; padding: 10px; }"
        ".like-active { background-color: transparent; color: #ffffff; border-radius: 999px; font-size: 24px; padding: 10px; }"
        ".more-btn { background-color: transparent; color: #c7c7cc; border-radius: 999px; font-size: 24px; font-weight: bold; padding: 10px 12px; }"
        ".pop-btn { background-color: transparent; color: #f5f5f5; border-radius: 12px; padding: 14px 18px; font-size: 17px; }"
        ".pop-btn:hover { background-color: #242428; }"
        ".q-btn { background-color: #1c1c1e; color: #e5e5ea; border-radius: 999px; font-size: 15px; padding: 8px 14px; }"
        ".player-bar { background-color: #161618; border-radius: 20px; margin: 6px 10px 8px 10px; padding: 12px 14px; }"
        ".bottom-nav { background-color: #09090b; border-top: 1px solid #18181b; padding: 8px 14px 10px 14px; }"
        ".nav-btn { background-color: transparent; color: #8e8e93; border-radius: 999px; padding: 12px 10px; font-size: 16px; font-weight: 600; }"
        ".nav-active { background-color: #222226; color: #ffffff; font-weight: 700; }"
        ".np-page { background: linear-gradient(to bottom, #161618, #000000 55%); }"
        ".ctrl-btn { background-color: #242428; color: #ffffff; border-radius: 999px; min-width: 52px; min-height: 52px; }"
        ".ctrl-active { background-color: #ffffff; color: #000000; }"
        ".play-btn { background-color: #ffffff; color: #000000; border-radius: 999px; min-width: 60px; min-height: 60px; }"
        ".np-play-btn { background-color: #ffffff; color: #000000; border-radius: 999px; min-width: 80px; min-height: 80px; }"
        ".np-ctrl-btn { background-color: transparent; color: #ffffff; border-radius: 999px; min-width: 58px; min-height: 58px; font-size: 22px; }"
        ".np-ctrl-active { background-color: #26262a; color: #ffffff; border-radius: 999px; min-width: 58px; min-height: 58px; font-size: 22px; }"
        "scale trough { background-color: #2c2c30; border-radius: 999px; min-height: 6px; }"
        "scale highlight { background-color: #ffffff; border-radius: 999px; min-height: 6px; }"
        "scale slider { background-color: #ffffff; border-radius: 999px; min-width: 18px; min-height: 18px; box-shadow: none; }"
        "popover { background-color: #1c1c1e; border: 1px solid #2c2c30; border-radius: 16px; }"
        ".lyric-line { font-size: 21px; color: #6e6e73; }"
        ".lyric-active { font-size: 25px; font-weight: 800; color: #ffffff; }"
        ".status-lbl { font-size: 14px; color: #8e8e93; }",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

static const char *CHALLENGE_HOOK =
"(function () {"
"  var notify = function (fn, arg) { try { window.webkit.messageHandlers.MonoNative.postMessage(fn + ':' + (arg == null ? '' : String(arg))); } catch (e) {} };"
"  var wrap = function (ts) {"
"    if (!ts || ts.__mono || typeof ts.render !== 'function') return ts;"
"    var render = ts.render;"
"    ts.render = function (el, opts) {"
"      var o = Object.assign({}, opts || {});"
"      var cb = o.callback, bi = o['before-interactive-callback'], ai = o['after-interactive-callback'], ec = o['error-callback'];"
"      o.callback = function (t) { notify('token', t); if (cb) return cb(t); };"
"      o['before-interactive-callback'] = function () { notify('state', 'interactive'); if (bi) return bi(); };"
"      o['after-interactive-callback'] = function () { notify('state', 'idle'); if (ai) return ai(); };"
"      o['error-callback'] = function (c) { notify('error', c); if (ec) return ec(c); };"
"      return render.call(this, el, o);"
"    };"
"    ts.__mono = true;"
"    return ts;"
"  };"
"  var onload;"
"  try {"
"    Object.defineProperty(window, 'onTurnstile', {"
"      configurable: true,"
"      get: function () { return onload; },"
"      set: function (fn) { onload = function () { wrap(window.turnstile); return fn.apply(this, arguments); }; }"
"    });"
"  } catch (e) {}"
"})();";

static void close_challenge_win(void) {
    if (g_app.challenge_win) {
        gtk_widget_destroy(g_app.challenge_win);
        g_app.challenge_win = NULL;
    }
}

static void on_challenge_msg(WebKitUserContentManager *ucm, WebKitJavascriptResult *res, gpointer d) {
    JSCValue *val = webkit_javascript_result_get_js_value(res);
    if (!val || !jsc_value_is_string(val)) return;
    char *msg = jsc_value_to_string(val);
    if (!msg) return;
    if (strncmp(msg, "token:", 6) == 0) {
        mono_linux_submit_token(g_app.core, msg + 6);
        close_challenge_win();
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Verified — tap track to play");
    } else if (strncmp(msg, "error:", 6) == 0) {
        mono_linux_challenge_error(g_app.core);
        close_challenge_win();
        gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Verification failed");
    }
    g_free(msg);
}

static void on_challenge_destroy(GtkWidget *w, gpointer d) {
    if (g_app.challenge_win == w) {
        g_app.challenge_win = NULL;
        mono_linux_challenge_error(g_app.core);
    }
}

static void show_challenge_window(void) {
    if (g_app.challenge_win) {
        gtk_window_present(GTK_WINDOW(g_app.challenge_win));
        return;
    }
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Playback Verification");
    gtk_window_set_default_size(GTK_WINDOW(win), 660, 560);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(g_app.window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);

    GtkWidget *wv = webkit_web_view_new();
    WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(wv));
    WebKitUserScript *script = webkit_user_script_new(
        CHALLENGE_HOOK,
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        NULL, NULL);
    webkit_user_content_manager_add_script(ucm, script);
    webkit_user_script_unref(script);
    webkit_user_content_manager_register_script_message_handler(ucm, "MonoNative");
    g_signal_connect(ucm, "script-message-received::MonoNative", G_CALLBACK(on_challenge_msg), NULL);

    WebKitSettings *ws = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(wv));
    webkit_settings_set_enable_javascript(ws, TRUE);
    webkit_settings_set_enable_webgl(ws, FALSE);
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(wv), "https://monochrome.st/challenge");

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *hint = gtk_label_new("Verifying playback... (complete check below if prompted)");
    gtk_widget_set_margin_top(hint, 8);
    gtk_widget_set_margin_bottom(hint, 4);
    gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), wv, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), box);
    g_signal_connect(win, "destroy", G_CALLBACK(on_challenge_destroy), NULL);
    g_app.challenge_win = win;
    gtk_widget_show_all(win);
}

static gboolean on_challenge_idle(gpointer data) {
    int state = GPOINTER_TO_INT(data);
    if (state == 1 || state == 2) show_challenge_window();
    else if (state == 0 || state == 3) close_challenge_win();
    return FALSE;
}

static void on_core_challenge(int state) {
    g_idle_add(on_challenge_idle, GINT_TO_POINTER(state));
}

/* ==================== ACCOUNT, SCROBBLE & DSP EXTRAS ==================== */
static void apply_dsp_to_gst(const char *json) {
    if (!json || !g_app.eq_elem) return;
    const char *end = json + strlen(json);
    char *en_s = json_obj_get_str(json, end, "eq_enabled");
    gboolean enabled = (strcmp(en_s, "true") == 0);
    g_free(en_s);

    const char *be = NULL;
    const char *bs = json_obj_find_val(json, end, "bands", &be);
    if (bs && *bs == '[') {
        const char *p = bs + 1;
        int idx = 0;
        while (p < be && *p && idx < 10) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            const char *ve = skip_json_val(p);
            if (*p == '{') {
                char *gs = json_obj_get_str(p, ve, "gain");
                double g = g_ascii_strtod(gs, NULL);
                g_free(gs);
                char prop[16];
                snprintf(prop, sizeof(prop), "band%d", idx);
                g_object_set(g_app.eq_elem, prop, enabled ? g : 0.0, NULL);
                if (g_app.eq_sliders[idx]) {
                    g_app.eq_updating = TRUE;
                    gtk_range_set_value(GTK_RANGE(g_app.eq_sliders[idx]), g);
                    g_app.eq_updating = FALSE;
                }
                idx++;
            }
            p = ve;
        }
    }
    if (g_app.eq_switch) {
        g_app.eq_updating = TRUE;
        gtk_switch_set_active(GTK_SWITCH(g_app.eq_switch), enabled);
        g_app.eq_updating = FALSE;
    }
    char *active_preset = json_obj_get_str(json, end, "preset");
    for (int i = 0; i < g_app.eq_preset_count; i++) {
        if (!g_app.eq_preset_btns[i]) continue;
        GtkStyleContext *ctx = gtk_widget_get_style_context(g_app.eq_preset_btns[i]);
        if (active_preset && active_preset[0] && g_app.eq_preset_ids[i] &&
            strcmp(g_app.eq_preset_ids[i], active_preset) == 0) {
            gtk_style_context_add_class(ctx, "sub-active");
        } else {
            gtk_style_context_remove_class(ctx, "sub-active");
        }
    }
    g_free(active_preset);
}

static void refresh_account_ui(void);
static void refresh_scrobble_ui(void);

static void on_acc_signin_clicked(GtkButton *b, gpointer d) {
    GtkWidget *em = (GtkWidget*)g_object_get_data(G_OBJECT(b), "email-entry");
    GtkWidget *pw = (GtkWidget*)g_object_get_data(G_OBJECT(b), "pass-entry");
    const char *e = gtk_entry_get_text(GTK_ENTRY(em));
    const char *p = gtk_entry_get_text(GTK_ENTRY(pw));
    char *res = mono_linux_account_sign_in(g_app.core, e, p);
    const char *end = res + strlen(res);
    char *ok = json_obj_get_str(res, end, "ok");
    char *err = json_obj_get_str(res, end, "error");
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl),
        (strcmp(ok, "true") == 0) ? "Signed in & syncing" : (err[0] ? err : "Sign in failed"));
    g_free(ok);
    g_free(err);
    mono_linux_free_str(res);
    refresh_account_ui();
}

static void on_acc_signup_clicked(GtkButton *b, gpointer d) {
    GtkWidget *em = (GtkWidget*)g_object_get_data(G_OBJECT(b), "email-entry");
    GtkWidget *pw = (GtkWidget*)g_object_get_data(G_OBJECT(b), "pass-entry");
    const char *e = gtk_entry_get_text(GTK_ENTRY(em));
    const char *p = gtk_entry_get_text(GTK_ENTRY(pw));
    char *res = mono_linux_account_sign_up(g_app.core, e, p);
    const char *end = res + strlen(res);
    char *ok = json_obj_get_str(res, end, "ok");
    char *err = json_obj_get_str(res, end, "error");
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl),
        (strcmp(ok, "true") == 0) ? "Account created (check email if needed)" : (err[0] ? err : "Sign up failed"));
    g_free(ok);
    g_free(err);
    mono_linux_free_str(res);
    refresh_account_ui();
}

static void on_acc_sync_clicked(GtkButton *b, gpointer d) {
    mono_linux_sync_now(g_app.core);
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Cloud sync triggered");
    refresh_account_ui();
}

static void on_acc_signout_clicked(GtkButton *b, gpointer d) {
    mono_linux_account_sign_out(g_app.core);
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Signed out");
    refresh_account_ui();
}

static void refresh_account_ui(void) {
    if (!g_app.acc_box) return;
    clear_container(g_app.acc_box);
    char *json = mono_linux_account_status(g_app.core);
    const char *end = json + strlen(json);
    char *si = json_obj_get_str(json, end, "signed_in");
    char *email = json_obj_get_str(json, end, "email");
    char *user = json_obj_get_str(json, end, "username");
    char *syncing = json_obj_get_str(json, end, "syncing");
    char *serr = json_obj_get_str(json, end, "sync_error");
    gboolean signed_in = (strcmp(si, "true") == 0);

    if (signed_in) {
        char *txt = g_strdup_printf("Signed in: %s%s%s",
            (email && email[0]) ? email : "User",
            (user && user[0]) ? " (@" : "",
            (user && user[0]) ? user : "");
        GtkWidget *lbl = gtk_label_new(txt);
        g_free(txt);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "big-sub");
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), lbl, FALSE, FALSE, 4);

        char *st_txt = g_strdup_printf("Cloud Sync: %s%s",
            (strcmp(syncing, "true") == 0) ? "Syncing..." : "Ready",
            (serr && serr[0]) ? serr : "");
        GtkWidget *slbl = gtk_label_new(st_txt);
        g_free(st_txt);
        gtk_label_set_xalign(GTK_LABEL(slbl), 0.0f);
        gtk_style_context_add_class(gtk_widget_get_style_context(slbl), "track-sub");
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), slbl, FALSE, FALSE, 4);

        GtkWidget *sync_btn = gtk_button_new_with_label("☁ Sync Now");
        gtk_style_context_add_class(gtk_widget_get_style_context(sync_btn), "tab-btn");
        g_signal_connect(sync_btn, "clicked", G_CALLBACK(on_acc_sync_clicked), NULL);
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), sync_btn, FALSE, FALSE, 6);

        GtkWidget *out_btn = gtk_button_new_with_label("Sign Out");
        gtk_style_context_add_class(gtk_widget_get_style_context(out_btn), "q-btn");
        g_signal_connect(out_btn, "clicked", G_CALLBACK(on_acc_signout_clicked), NULL);
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), out_btn, FALSE, FALSE, 6);
    } else {
        GtkWidget *lbl = gtk_label_new("Monochrome Cloud Account");
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "big-sub");
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), lbl, FALSE, FALSE, 4);

        GtkWidget *em = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(em), "Email");
        GtkWidget *pw = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(pw), "Password");
        gtk_entry_set_visibility(GTK_ENTRY(pw), FALSE);
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), em, FALSE, FALSE, 4);
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), pw, FALSE, FALSE, 4);

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *in_btn = gtk_button_new_with_label("Sign In");
        GtkWidget *up_btn = gtk_button_new_with_label("Sign Up");
        gtk_style_context_add_class(gtk_widget_get_style_context(in_btn), "qual-btn");
        gtk_style_context_add_class(gtk_widget_get_style_context(up_btn), "tab-btn");
        g_object_set_data(G_OBJECT(in_btn), "email-entry", em);
        g_object_set_data(G_OBJECT(in_btn), "pass-entry", pw);
        g_object_set_data(G_OBJECT(up_btn), "email-entry", em);
        g_object_set_data(G_OBJECT(up_btn), "pass-entry", pw);
        g_signal_connect(in_btn, "clicked", G_CALLBACK(on_acc_signin_clicked), NULL);
        g_signal_connect(up_btn, "clicked", G_CALLBACK(on_acc_signup_clicked), NULL);
        gtk_box_pack_start(GTK_BOX(row), in_btn, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(row), up_btn, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(g_app.acc_box), row, FALSE, FALSE, 6);
    }

    g_free(si);
    g_free(email);
    g_free(user);
    g_free(syncing);
    g_free(serr);
    mono_linux_free_str(json);
    gtk_widget_show_all(g_app.acc_box);
}

static void on_scr_lastfm_login(GtkButton *b, gpointer d) {
    GtkWidget *ue = (GtkWidget*)g_object_get_data(G_OBJECT(b), "u-entry");
    GtkWidget *pe = (GtkWidget*)g_object_get_data(G_OBJECT(b), "p-entry");
    char *res = mono_linux_scrobble_login_lastfm(g_app.core,
        gtk_entry_get_text(GTK_ENTRY(ue)), gtk_entry_get_text(GTK_ENTRY(pe)));
    const char *end = res + strlen(res);
    char *ok = json_obj_get_str(res, end, "ok");
    char *err = json_obj_get_str(res, end, "error");
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl),
        (strcmp(ok, "true") == 0) ? "Last.fm connected" : (err[0] ? err : "Last.fm failed"));
    g_free(ok);
    g_free(err);
    mono_linux_free_str(res);
    refresh_scrobble_ui();
}

static void on_scr_lb_save(GtkButton *b, gpointer d) {
    GtkWidget *te = (GtkWidget*)g_object_get_data(G_OBJECT(b), "t-entry");
    GtkWidget *ue = (GtkWidget*)g_object_get_data(G_OBJECT(b), "u-entry");
    char *res = mono_linux_scrobble_set_listenbrainz(g_app.core,
        gtk_entry_get_text(GTK_ENTRY(te)), gtk_entry_get_text(GTK_ENTRY(ue)));
    const char *end = res + strlen(res);
    char *ok = json_obj_get_str(res, end, "ok");
    char *err = json_obj_get_str(res, end, "error");
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl),
        (strcmp(ok, "true") == 0) ? "ListenBrainz connected" : (err[0] ? err : "ListenBrainz failed"));
    g_free(ok);
    g_free(err);
    mono_linux_free_str(res);
    refresh_scrobble_ui();
}

static void on_scr_disc(GtkButton *b, gpointer svc) {
    mono_linux_scrobble_disconnect(g_app.core, (const char*)svc);
    refresh_scrobble_ui();
}

static void refresh_scrobble_ui(void) {
    if (!g_app.scr_box) return;
    clear_container(g_app.scr_box);
    char *json = mono_linux_scrobble_state(g_app.core);
    const char *end = json + strlen(json);
    char *qd = json_obj_get_str(json, end, "queued");
    char *lb_url = json_obj_get_str(json, end, "listenbrainz_url");

    gboolean lfm_conn = FALSE, lb_conn = FALSE;
    char *lfm_user = NULL, *lb_user = NULL;
    const char *ae = NULL;
    const char *as = json_obj_find_val(json, end, "accounts", &ae);
    if (as && *as == '[') {
        const char *p = as + 1;
        while (p < ae && *p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            const char *ve = skip_json_val(p);
            if (*p == '{') {
                char *svc = json_obj_get_str(p, ve, "service");
                char *cn = json_obj_get_str(p, ve, "connected");
                char *un = json_obj_get_str(p, ve, "username");
                if (strcmp(svc, "lastfm") == 0 && strcmp(cn, "true") == 0) {
                    lfm_conn = TRUE;
                    lfm_user = g_strdup(un);
                } else if (strcmp(svc, "listenbrainz") == 0 && strcmp(cn, "true") == 0) {
                    lb_conn = TRUE;
                    lb_user = g_strdup(un);
                }
                g_free(svc);
                g_free(cn);
                g_free(un);
            }
            p = ve;
        }
    }

    char *qtxt = g_strdup_printf("Queued scrobbles: %s", qd);
    GtkWidget *qlbl = gtk_label_new(qtxt);
    g_free(qtxt);
    gtk_label_set_xalign(GTK_LABEL(qlbl), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(qlbl), "status-lbl");
    gtk_box_pack_start(GTK_BOX(g_app.scr_box), qlbl, FALSE, FALSE, 4);

    /* Last.fm */
    GtkWidget *lfm_hdr = gtk_label_new("Last.fm");
    gtk_label_set_xalign(GTK_LABEL(lfm_hdr), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(lfm_hdr), "big-sub");
    gtk_box_pack_start(GTK_BOX(g_app.scr_box), lfm_hdr, FALSE, FALSE, 6);
    if (lfm_conn) {
        char *t = g_strdup_printf("Connected as %s", lfm_user ? lfm_user : "user");
        GtkWidget *l = gtk_label_new(t);
        g_free(t);
        gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), l, FALSE, FALSE, 2);
        GtkWidget *db = gtk_button_new_with_label("Disconnect Last.fm");
        gtk_style_context_add_class(gtk_widget_get_style_context(db), "q-btn");
        g_signal_connect(db, "clicked", G_CALLBACK(on_scr_disc), (gpointer)"lastfm");
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), db, FALSE, FALSE, 4);
    } else {
        GtkWidget *lu = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(lu), "Last.fm Username");
        GtkWidget *lp = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(lp), "Last.fm Password");
        gtk_entry_set_visibility(GTK_ENTRY(lp), FALSE);
        GtkWidget *lb = gtk_button_new_with_label("Connect Last.fm");
        gtk_style_context_add_class(gtk_widget_get_style_context(lb), "tab-btn");
        g_object_set_data(G_OBJECT(lb), "u-entry", lu);
        g_object_set_data(G_OBJECT(lb), "p-entry", lp);
        g_signal_connect(lb, "clicked", G_CALLBACK(on_scr_lastfm_login), NULL);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), lu, FALSE, FALSE, 2);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), lp, FALSE, FALSE, 2);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), lb, FALSE, FALSE, 4);
    }

    /* ListenBrainz */
    GtkWidget *lb_hdr = gtk_label_new("ListenBrainz");
    gtk_label_set_xalign(GTK_LABEL(lb_hdr), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(lb_hdr), "big-sub");
    gtk_box_pack_start(GTK_BOX(g_app.scr_box), lb_hdr, FALSE, FALSE, 8);
    if (lb_conn) {
        char *t = g_strdup_printf("Connected as %s", lb_user ? lb_user : "token");
        GtkWidget *l = gtk_label_new(t);
        g_free(t);
        gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), l, FALSE, FALSE, 2);
        GtkWidget *db = gtk_button_new_with_label("Disconnect ListenBrainz");
        gtk_style_context_add_class(gtk_widget_get_style_context(db), "q-btn");
        g_signal_connect(db, "clicked", G_CALLBACK(on_scr_disc), (gpointer)"listenbrainz");
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), db, FALSE, FALSE, 4);
    } else {
        GtkWidget *lt = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(lt), "ListenBrainz User Token");
        GtkWidget *lu = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(lu), (lb_url && lb_url[0]) ? lb_url : "https://api.listenbrainz.org");
        GtkWidget *sb = gtk_button_new_with_label("Connect ListenBrainz");
        gtk_style_context_add_class(gtk_widget_get_style_context(sb), "tab-btn");
        g_object_set_data(G_OBJECT(sb), "t-entry", lt);
        g_object_set_data(G_OBJECT(sb), "u-entry", lu);
        g_signal_connect(sb, "clicked", G_CALLBACK(on_scr_lb_save), NULL);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), lt, FALSE, FALSE, 2);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), lu, FALSE, FALSE, 2);
        gtk_box_pack_start(GTK_BOX(g_app.scr_box), sb, FALSE, FALSE, 4);
    }

    g_free(lfm_user);
    g_free(lb_user);
    g_free(qd);
    g_free(lb_url);
    mono_linux_free_str(json);
    gtk_widget_show_all(g_app.scr_box);
}

static void on_eq_switch_toggled(GObject *sw, GParamSpec *ps, gpointer d) {
    if (g_app.eq_updating) return;
    gboolean on = gtk_switch_get_active(GTK_SWITCH(sw));
    char *json = mono_linux_dsp_toggle(g_app.core, on ? 1 : 0);
    apply_dsp_to_gst(json);
    mono_linux_free_str(json);
}

static void on_eq_preset_clicked(GtkButton *b, gpointer id) {
    char *json = mono_linux_dsp_apply_preset(g_app.core, (const char*)id);
    apply_dsp_to_gst(json);
    mono_linux_free_str(json);
}

static void on_eq_reset_clicked(GtkButton *b, gpointer d) {
    char *json = mono_linux_dsp_reset(g_app.core);
    apply_dsp_to_gst(json);
    mono_linux_free_str(json);
}

static void on_eq_slider_changed(GtkRange *range, gpointer idx_p) {
    if (g_app.eq_updating) return;
    int idx = GPOINTER_TO_INT(idx_p);
    double val = gtk_range_get_value(range);
    char *json = mono_linux_dsp_set_band(g_app.core, idx, val);
    apply_dsp_to_gst(json);
    mono_linux_free_str(json);
}

static void build_eq_ui(void) {
    clear_container(g_app.eq_box);
    for (int i = 0; i < g_app.eq_preset_count; i++) {
        g_free(g_app.eq_preset_ids[i]);
        g_app.eq_preset_ids[i] = NULL;
        g_app.eq_preset_btns[i] = NULL;
    }
    g_app.eq_preset_count = 0;
    char *json = mono_linux_dsp_state(g_app.core);
    const char *end = json + strlen(json);

    GtkWidget *top_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *lbl = gtk_label_new("10-Band Equalizer");
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "big-sub");
    g_app.eq_switch = gtk_switch_new();
    g_signal_connect(g_app.eq_switch, "notify::active", G_CALLBACK(on_eq_switch_toggled), NULL);
    GtkWidget *rst = gtk_button_new_with_label("Reset");
    gtk_style_context_add_class(gtk_widget_get_style_context(rst), "q-btn");
    g_signal_connect(rst, "clicked", G_CALLBACK(on_eq_reset_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(top_row), lbl, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(top_row), rst, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top_row), g_app.eq_switch, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(g_app.eq_box), top_row, FALSE, FALSE, 4);

    /* Presets flow */
    GtkWidget *pflow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(pflow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(pflow), 4);
    const char *pe = NULL;
    const char *ps = json_obj_find_val(json, end, "presets", &pe);
    if (ps && *ps == '[') {
        const char *p = ps + 1;
        while (p < pe && *p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            const char *ve = skip_json_val(p);
            if (*p == '{') {
                char *pid = json_obj_get_str(p, ve, "id");
                char *pname = json_obj_get_str(p, ve, "name");
                GtkWidget *pb = gtk_button_new_with_label(pname);
                gtk_style_context_add_class(gtk_widget_get_style_context(pb), "sub-btn");
                if (g_app.eq_preset_count < 24) {
                    g_app.eq_preset_btns[g_app.eq_preset_count] = pb;
                    g_app.eq_preset_ids[g_app.eq_preset_count] = g_strdup(pid);
                    g_app.eq_preset_count++;
                }
                g_signal_connect_data(pb, "clicked", G_CALLBACK(on_eq_preset_clicked), pid, (GClosureNotify)g_free, 0);
                gtk_container_add(GTK_CONTAINER(pflow), pb);
                g_free(pname);
            }
            p = ve;
        }
    }
    gtk_box_pack_start(GTK_BOX(g_app.eq_box), pflow, FALSE, FALSE, 6);

    const char *freq_labels[10] = { "31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
    for (int i = 0; i < 10; i++) {
        GtkWidget *brow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *fl = gtk_label_new(freq_labels[i]);
        gtk_widget_set_size_request(fl, 42, -1);
        gtk_style_context_add_class(gtk_widget_get_style_context(fl), "track-sub");
        GtkWidget *sc = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -12.0, 12.0, 0.5);
        gtk_scale_set_value_pos(GTK_SCALE(sc), GTK_POS_RIGHT);
        g_signal_connect(sc, "value-changed", G_CALLBACK(on_eq_slider_changed), GINT_TO_POINTER(i));
        g_app.eq_sliders[i] = sc;
        gtk_box_pack_start(GTK_BOX(brow), fl, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(brow), sc, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(g_app.eq_box), brow, FALSE, FALSE, 2);
    }

    apply_dsp_to_gst(json);
    mono_linux_free_str(json);
    gtk_widget_show_all(g_app.eq_box);
}

static void on_open_extras(GtkButton *b, gpointer d) {
    refresh_account_ui();
    refresh_scrobble_ui();
    build_eq_ui();
    const char *cur = gtk_stack_get_visible_child_name(GTK_STACK(g_app.extras_stack));
    on_extras_subtab(NULL, (gpointer)(cur ? cur : "account"));
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "extras");
}

static void on_close_extras(GtkButton *b, gpointer d) {
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "browse");
}

static void on_extras_subtab(GtkButton *b, gpointer name) {
    const char *n = (const char*)name;
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.extras_stack), n);
    int idx = (strcmp(n, "account") == 0) ? 0 : (strcmp(n, "scrobble") == 0 ? 1 : 2);
    for (int i = 0; i < 3; i++) {
        if (!g_app.extras_tab_btns[i]) continue;
        GtkStyleContext *ctx = gtk_widget_get_style_context(g_app.extras_tab_btns[i]);
        if (i == idx) gtk_style_context_add_class(ctx, "sub-active");
        else gtk_style_context_remove_class(ctx, "sub-active");
    }
}

/* ==================== MPRIS2 D-BUS MEDIA CONTROLS ==================== */
static const char *MPRIS_XML =
"<node>"
"  <interface name='org.mpris.MediaPlayer2'>"
"    <method name='Raise'/>"
"    <method name='Quit'/>"
"    <property name='CanQuit' type='b' access='read'/>"
"    <property name='CanRaise' type='b' access='read'/>"
"    <property name='HasTrackList' type='b' access='read'/>"
"    <property name='Identity' type='s' access='read'/>"
"    <property name='DesktopEntry' type='s' access='read'/>"
"  </interface>"
"  <interface name='org.mpris.MediaPlayer2.Player'>"
"    <method name='Next'/>"
"    <method name='Previous'/>"
"    <method name='Pause'/>"
"    <method name='PlayPause'/>"
"    <method name='Stop'/>"
"    <method name='Play'/>"
"    <method name='Seek'><arg direction='in' name='Offset' type='x'/></method>"
"    <property name='PlaybackStatus' type='s' access='read'/>"
"    <property name='Metadata' type='a{sv}' access='read'/>"
"    <property name='Position' type='x' access='read'/>"
"    <property name='CanGoNext' type='b' access='read'/>"
"    <property name='CanGoPrevious' type='b' access='read'/>"
"    <property name='CanPlay' type='b' access='read'/>"
"    <property name='CanPause' type='b' access='read'/>"
"    <property name='CanSeek' type='b' access='read'/>"
"    <property name='CanControl' type='b' access='read'/>"
"  </interface>"
"</node>";

static GVariant* mpris_build_metadata(void) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    TrackItem *t = (g_app.queue && g_app.queue_idx >= 0 && g_app.queue_idx < (int)g_app.queue->len)
        ? (TrackItem*)g_ptr_array_index(g_app.queue, g_app.queue_idx) : NULL;
    if (t) {
        GString *clean_id = g_string_new("/org/mpris/MediaPlayer2/Track/");
        if (t->id && t->id[0]) {
            for (const char *p = t->id; *p; p++) {
                char c = *p;
                if (g_ascii_isalnum(c) || c == '_') g_string_append_c(clean_id, c);
                else g_string_append_c(clean_id, '_');
            }
        } else {
            g_string_append_c(clean_id, '0');
        }
        g_variant_builder_add(&b, "{sv}", "mpris:trackid", g_variant_new_object_path(clean_id->str));
        g_string_free(clean_id, TRUE);
        if (t->title && t->title[0])
            g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(t->title));
        if (t->artist && t->artist[0]) {
            const char *arts[] = { t->artist, NULL };
            g_variant_builder_add(&b, "{sv}", "xesam:artist", g_variant_new_strv(arts, 1));
        }
        if (t->album && t->album[0])
            g_variant_builder_add(&b, "{sv}", "xesam:album", g_variant_new_string(t->album));
        if (t->duration_ms > 0)
            g_variant_builder_add(&b, "{sv}", "mpris:length", g_variant_new_int64(t->duration_ms * 1000));
        if (t->artwork && t->artwork[0])
            g_variant_builder_add(&b, "{sv}", "mpris:artUrl", g_variant_new_string(t->artwork));
    } else {
        g_variant_builder_add(&b, "{sv}", "mpris:trackid",
            g_variant_new_object_path("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
    }
    return g_variant_builder_end(&b);
}

static const char* mpris_status_str(void) {
    if (g_app.is_playing) return "Playing";
    if (g_app.queue_idx >= 0) return "Paused";
    return "Stopped";
}

static void mpris_emit_changed(void) {
    if (!g_app.dbus_conn) return;
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&props, "{sv}", "PlaybackStatus", g_variant_new_string(mpris_status_str()));
    g_variant_builder_add(&props, "{sv}", "Metadata", mpris_build_metadata());
    GVariantBuilder inv;
    g_variant_builder_init(&inv, G_VARIANT_TYPE("as"));
    g_dbus_connection_emit_signal(g_app.dbus_conn, NULL, "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties", "PropertiesChanged",
        g_variant_new("(sa{sv}as)", "org.mpris.MediaPlayer2.Player", &props, &inv), NULL);
}

static void mpris_method_call(GDBusConnection *conn, const char *sender, const char *obj,
    const char *iface, const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer d) {
    if (strcmp(iface, "org.mpris.MediaPlayer2") == 0) {
        if (strcmp(method, "Raise") == 0) gtk_window_present(GTK_WINDOW(g_app.window));
        else if (strcmp(method, "Quit") == 0) gtk_main_quit();
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }
    if (strcmp(method, "PlayPause") == 0) on_play_pause(NULL, NULL);
    else if (strcmp(method, "Play") == 0) { if (!g_app.is_playing) on_play_pause(NULL, NULL); }
    else if (strcmp(method, "Pause") == 0) { if (g_app.is_playing) on_play_pause(NULL, NULL); }
    else if (strcmp(method, "Stop") == 0) {
        gst_element_set_state(g_app.playbin, GST_STATE_NULL);
        g_app.is_playing = FALSE;
        set_btn_icon(g_app.play_btn, "media-playback-start-symbolic", 24);
        set_btn_icon(g_app.np_play_btn, "media-playback-start-symbolic", 32);
        mpris_emit_changed();
    } else if (strcmp(method, "Next") == 0) on_next(NULL, NULL);
    else if (strcmp(method, "Previous") == 0) on_prev(NULL, NULL);
    else if (strcmp(method, "Seek") == 0) {
        gint64 off_us = 0;
        g_variant_get(params, "(x)", &off_us);
        gint64 pos = 0;
        if (gst_element_query_position(g_app.playbin, GST_FORMAT_TIME, &pos)) {
            gint64 target = pos + off_us * 1000;
            if (target < 0) target = 0;
            gst_element_seek_simple(g_app.playbin, GST_FORMAT_TIME,
                GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, target);
        }
    }
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant* mpris_get_prop(GDBusConnection *conn, const char *sender, const char *obj,
    const char *iface, const char *prop, GError **err, gpointer d) {
    if (strcmp(iface, "org.mpris.MediaPlayer2") == 0) {
        if (strcmp(prop, "CanQuit") == 0) return g_variant_new_boolean(TRUE);
        if (strcmp(prop, "CanRaise") == 0) return g_variant_new_boolean(TRUE);
        if (strcmp(prop, "HasTrackList") == 0) return g_variant_new_boolean(FALSE);
        if (strcmp(prop, "Identity") == 0) return g_variant_new_string("Monochrome");
        if (strcmp(prop, "DesktopEntry") == 0) return g_variant_new_string("monochrome");
        return NULL;
    }
    if (strcmp(prop, "PlaybackStatus") == 0) return g_variant_new_string(mpris_status_str());
    if (strcmp(prop, "Metadata") == 0) return mpris_build_metadata();
    if (strcmp(prop, "Position") == 0) {
        gint64 pos = 0;
        gst_element_query_position(g_app.playbin, GST_FORMAT_TIME, &pos);
        return g_variant_new_int64(pos / 1000);
    }
    if (strcmp(prop, "CanGoNext") == 0 || strcmp(prop, "CanGoPrevious") == 0 ||
        strcmp(prop, "CanPlay") == 0 || strcmp(prop, "CanPause") == 0 ||
        strcmp(prop, "CanSeek") == 0 || strcmp(prop, "CanControl") == 0)
        return g_variant_new_boolean(TRUE);
    return NULL;
}

static const GDBusInterfaceVTable MPRIS_VT = { mpris_method_call, mpris_get_prop, NULL };

static void on_mpris_bus_acquired(GDBusConnection *conn, const char *name, gpointer d) {
    g_app.dbus_conn = conn;
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(MPRIS_XML, NULL);
    if (!info) return;
    for (int i = 0; info->interfaces[i]; i++) {
        g_dbus_connection_register_object(conn, "/org/mpris/MediaPlayer2",
            info->interfaces[i], &MPRIS_VT, NULL, NULL, NULL);
    }
    g_dbus_node_info_unref(info);
}

static void mpris_init(void) {
    g_app.mpris_owner_id = g_bus_own_name(G_BUS_TYPE_SESSION,
        "org.mpris.MediaPlayer2.monochrome", G_BUS_NAME_OWNER_FLAGS_NONE,
        on_mpris_bus_acquired, NULL, NULL, NULL, NULL);
}

int main(int argc, char **argv) {
    setenv("LD_PRELOAD", "/usr/local/lib/libglx_stub.so", 1);
    setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", 1);
    setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", 1);
    gtk_init(&argc, &argv);
    gst_init(&argc, &argv);
    apply_css();

    const char *home = g_get_home_dir();
    g_app.data_dir = g_build_filename(home, ".local", "share", "monochrome", NULL);
    load_quality_pref(&g_app);
    mono_linux_set_challenge_cb(on_core_challenge);
    g_app.core = mono_linux_init(g_app.data_dir);
    g_mutex_init(&g_app.art_mutex);
    g_app.art_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    g_app.queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    g_app.queue_idx = -1;
    g_app.active_lyric_idx = -1;

    g_app.playbin = gst_element_factory_make("playbin", "mono-playbin");
    g_app.eq_elem = gst_element_factory_make("equalizer-10bands", "mono-eq");
    if (g_app.eq_elem) {
        g_object_set(g_app.playbin, "audio-filter", g_app.eq_elem, NULL);
        char *djson = mono_linux_dsp_state(g_app.core);
        apply_dsp_to_gst(djson);
        mono_linux_free_str(djson);
    }
    GstElement *sink = gst_element_factory_make("pulsesink", "mono-pulsesink");
    if (sink) g_object_set(g_app.playbin, "audio-sink", sink, NULL);
    GstBus *bus = gst_element_get_bus(g_app.playbin);
    gst_bus_add_watch(bus, on_gst_bus, NULL);
    gst_object_unref(bus);

    g_app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_app.window), "Monochrome");
    gtk_window_set_default_size(GTK_WINDOW(g_app.window), 720, 1400);
    g_signal_connect(g_app.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    g_app.main_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_app.main_stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_container_add(GTK_CONTAINER(g_app.window), g_app.main_stack);

    /* ==================== PAGE 1: BROWSE ==================== */
    GtkWidget *browse_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(top), "mono-top");
    gtk_widget_set_margin_start(top, 12);
    gtk_widget_set_margin_end(top, 12);
    gtk_widget_set_margin_top(top, 10);
    gtk_widget_set_margin_bottom(top, 10);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *app_lbl = gtk_label_new("MONOCHROME");
    gtk_style_context_add_class(gtk_widget_get_style_context(app_lbl), "mono-title");
    gtk_label_set_xalign(GTK_LABEL(app_lbl), 0.0f);
    gtk_box_pack_start(GTK_BOX(hdr), app_lbl, TRUE, TRUE, 0);

    g_app.status_lbl = gtk_label_new("Ready");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.status_lbl), "status-lbl");
    gtk_box_pack_end(GTK_BOX(hdr), g_app.status_lbl, FALSE, FALSE, 0);

    g_app.quality_btn = gtk_button_new_with_label("Q: High");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.quality_btn), "qual-btn");
    g_signal_connect(g_app.quality_btn, "clicked", G_CALLBACK(on_quality_cycle), NULL);
    gtk_box_pack_end(GTK_BOX(hdr), g_app.quality_btn, FALSE, FALSE, 4);

    GtkWidget *gear_btn = gtk_button_new();
    set_btn_icon(gear_btn, "emblem-system-symbolic", 20);
    gtk_style_context_add_class(gtk_widget_get_style_context(gear_btn), "q-btn");
    g_signal_connect(gear_btn, "clicked", G_CALLBACK(on_open_extras), NULL);
    gtk_box_pack_end(GTK_BOX(hdr), gear_btn, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(top), hdr, FALSE, FALSE, 0);

    g_app.search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.search_entry), "Search tracks, artists, albums...");
    GtkWidget *go_btn = gtk_button_new_with_label("Go");
    gtk_style_context_add_class(gtk_widget_get_style_context(go_btn), "tab-btn");
    gtk_box_pack_start(GTK_BOX(g_app.search_box), g_app.search_entry, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(g_app.search_box), go_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_app.search_box, FALSE, FALSE, 0);

    GtkWidget *sub_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sub_scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    g_app.sub_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(sub_scroll), g_app.sub_bar);
    gtk_box_pack_start(GTK_BOX(top), sub_scroll, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(browse_root), top, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.list_box = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.list_box), TRUE);
    g_signal_connect(g_app.list_box, "row-activated", G_CALLBACK(on_list_row_activated), NULL);
    gtk_container_add(GTK_CONTAINER(scroll), g_app.list_box);
    gtk_box_pack_start(GTK_BOX(browse_root), scroll, TRUE, TRUE, 0);

    /* Bottom mini-player bar */
    GtkWidget *pbar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(pbar), "player-bar");

    GtkWidget *pinfo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    g_app.art_img = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(g_app.art_img, 76, 76);
    gtk_box_pack_start(GTK_BOX(pinfo), g_app.art_img, FALSE, FALSE, 0);

    GtkWidget *pmeta = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    g_app.np_title = gtk_label_new("Not Playing");
    gtk_label_set_xalign(GTK_LABEL(g_app.np_title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_title), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_title), "track-title");

    g_app.np_artist = gtk_label_new("Tap Search or Discover");
    gtk_label_set_xalign(GTK_LABEL(g_app.np_artist), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_artist), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_artist), "track-sub");

    g_app.time_lbl = gtk_label_new("0:00 / 0:00");
    gtk_label_set_xalign(GTK_LABEL(g_app.time_lbl), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.time_lbl), "status-lbl");

    gtk_box_pack_start(GTK_BOX(pmeta), g_app.np_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pmeta), g_app.np_artist, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pmeta), g_app.time_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pinfo), pmeta, TRUE, TRUE, 0);

    GtkWidget *expand_btn = gtk_button_new();
    GtkWidget *prev_btn = gtk_button_new();
    g_app.play_btn = gtk_button_new();
    GtkWidget *next_btn = gtk_button_new();
    set_btn_icon(expand_btn, "go-up-symbolic", 22);
    set_btn_icon(prev_btn, "media-skip-backward-symbolic", 22);
    set_btn_icon(g_app.play_btn, "media-playback-start-symbolic", 24);
    set_btn_icon(next_btn, "media-skip-forward-symbolic", 22);
    gtk_style_context_add_class(gtk_widget_get_style_context(expand_btn), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(prev_btn), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.play_btn), "play-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(next_btn), "ctrl-btn");
    gtk_box_pack_end(GTK_BOX(pinfo), expand_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pinfo), next_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pinfo), g_app.play_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pinfo), prev_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pbar), pinfo, FALSE, FALSE, 0);

    g_app.progress_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 1.0, 0.01);
    gtk_scale_set_draw_value(GTK_SCALE(g_app.progress_scale), FALSE);
    gtk_box_pack_start(GTK_BOX(pbar), g_app.progress_scale, FALSE, FALSE, 0);
    /* Bottom Navigation Bar (Android Monochrome 3-tab layout) */
    GtkWidget *bnav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(bnav), "bottom-nav");
    GtkWidget *b_home = gtk_button_new_with_label("Home");
    GtkWidget *b_search = gtk_button_new_with_label("Search");
    GtkWidget *b_lib = gtk_button_new_with_label("Library");
    g_app.tab_btns[0] = b_home;
    g_app.tab_btns[1] = b_search;
    g_app.tab_btns[2] = b_lib;
    gtk_style_context_add_class(gtk_widget_get_style_context(b_home), "nav-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_search), "nav-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_lib), "nav-btn");
    gtk_box_pack_start(GTK_BOX(bnav), b_home, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bnav), b_search, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bnav), b_lib, TRUE, TRUE, 0);

    gtk_box_pack_end(GTK_BOX(browse_root), bnav, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(browse_root), pbar, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(g_app.main_stack), browse_root, "browse");

    /* ==================== PAGE 2: DETAIL (ALBUM/ARTIST/PLAYLIST) ==================== */
    GtkWidget *det_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *det_top = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(det_top), "mono-top");
    gtk_widget_set_margin_start(det_top, 12);
    gtk_widget_set_margin_end(det_top, 12);
    gtk_widget_set_margin_top(det_top, 10);
    gtk_widget_set_margin_bottom(det_top, 10);

    GtkWidget *det_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *det_back = gtk_button_new_with_label("← Back");
    gtk_style_context_add_class(gtk_widget_get_style_context(det_back), "tab-btn");
    g_signal_connect(det_back, "clicked", G_CALLBACK(on_detail_back), NULL);
    gtk_box_pack_start(GTK_BOX(det_bar), det_back, FALSE, FALSE, 0);

    g_app.detail_play_btn = gtk_button_new_with_label("▶ Play All");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.detail_play_btn), "qual-btn");
    g_signal_connect(g_app.detail_play_btn, "clicked", G_CALLBACK(on_detail_play_all), NULL);
    gtk_box_pack_end(GTK_BOX(det_bar), g_app.detail_play_btn, FALSE, FALSE, 0);

    g_app.detail_save_btn = gtk_button_new_with_label("☆ Save");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.detail_save_btn), "tab-btn");
    g_signal_connect(g_app.detail_save_btn, "clicked", G_CALLBACK(on_detail_save_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(det_bar), g_app.detail_save_btn, FALSE, FALSE, 0);

    g_app.detail_export_btn = gtk_button_new_with_label("Export");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.detail_export_btn), "tab-btn");
    g_signal_connect(g_app.detail_export_btn, "clicked", G_CALLBACK(on_detail_export_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(det_bar), g_app.detail_export_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(det_top), det_bar, FALSE, FALSE, 0);

    g_app.detail_title_lbl = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_app.detail_title_lbl), 0.0f);
    gtk_label_set_line_wrap(GTK_LABEL(g_app.detail_title_lbl), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.detail_title_lbl), "big-title");
    gtk_box_pack_start(GTK_BOX(det_top), g_app.detail_title_lbl, FALSE, FALSE, 0);

    g_app.detail_sub_lbl = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_app.detail_sub_lbl), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.detail_sub_lbl), "track-sub");
    gtk_box_pack_start(GTK_BOX(det_top), g_app.detail_sub_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(det_root), det_top, FALSE, FALSE, 0);

    GtkWidget *det_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(det_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.detail_list = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.detail_list), TRUE);
    g_signal_connect(g_app.detail_list, "row-activated", G_CALLBACK(on_list_row_activated), NULL);
    gtk_container_add(GTK_CONTAINER(det_scroll), g_app.detail_list);
    gtk_box_pack_start(GTK_BOX(det_root), det_scroll, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(g_app.main_stack), det_root, "detail");

    /* ==================== PAGE 3: NOW PLAYING ==================== */
    g_app.np_bg_css = gtk_css_provider_new();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(g_app.np_bg_css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);

    GtkWidget *np_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(np_root), "np-page");

    /* Minimal Top Bar: ↓ Back | Quality Pill | ⋯ Menu */
    GtkWidget *np_top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(np_top, 16);
    gtk_widget_set_margin_end(np_top, 16);
    gtk_widget_set_margin_top(np_top, 14);
    gtk_widget_set_margin_bottom(np_top, 8);

    GtkWidget *back_btn = gtk_button_new_with_label("⌄");
    gtk_style_context_add_class(gtk_widget_get_style_context(back_btn), "more-btn");
    g_signal_connect(back_btn, "clicked", G_CALLBACK(on_close_np), NULL);
    gtk_box_pack_start(GTK_BOX(np_top), back_btn, FALSE, FALSE, 0);

    g_app.np_quality_lbl = gtk_label_new("High");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_quality_lbl), "qual-btn");
    gtk_box_pack_start(GTK_BOX(np_top), g_app.np_quality_lbl, TRUE, FALSE, 0);

    GtkWidget *np_more_btn = gtk_button_new_with_label("⋯");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_more_btn), "more-btn");
    g_signal_connect(np_more_btn, "clicked", G_CALLBACK(on_np_more_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(np_top), np_more_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_root), np_top, FALSE, FALSE, 0);

    g_app.np_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_app.np_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_box_pack_start(GTK_BOX(np_root), g_app.np_stack, TRUE, TRUE, 0);

    /* Sub-tab 1: Player */
    GtkWidget *pl_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_start(pl_box, 28);
    gtk_widget_set_margin_end(pl_box, 28);
    gtk_widget_set_margin_top(pl_box, 12);
    gtk_widget_set_margin_bottom(pl_box, 12);

    g_app.np_big_art = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(g_app.np_big_art, 520, 520);
    gtk_widget_set_vexpand(g_app.np_big_art, TRUE);
    gtk_widget_set_halign(g_app.np_big_art, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(g_app.np_big_art, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_big_art, TRUE, TRUE, 8);

    /* Left-aligned Track Info + Right Heart */
    GtkWidget *info_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *info_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(info_col, TRUE);

    g_app.np_big_title = gtk_label_new("Not Playing");
    gtk_label_set_xalign(GTK_LABEL(g_app.np_big_title), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_big_title), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_title), "big-title");
    gtk_box_pack_start(GTK_BOX(info_col), g_app.np_big_title, FALSE, FALSE, 0);

    g_app.np_big_artist = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_app.np_big_artist), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_big_artist), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_artist), "big-sub");
    gtk_box_pack_start(GTK_BOX(info_col), g_app.np_big_artist, FALSE, FALSE, 0);

    g_app.np_big_album = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_app.np_big_album), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_big_album), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_album), "track-sub");
    gtk_box_pack_start(GTK_BOX(info_col), g_app.np_big_album, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(info_row), info_col, TRUE, TRUE, 0);

    g_app.np_like_btn = gtk_button_new_with_label("♡");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_like_btn), "like-btn");
    g_signal_connect(g_app.np_like_btn, "clicked", G_CALLBACK(on_np_like_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(info_row), g_app.np_like_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pl_box), info_row, FALSE, FALSE, 0);

    /* Seek Bar + Split Time Labels */
    GtkWidget *seek_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_app.np_progress_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 1.0, 0.01);
    gtk_scale_set_draw_value(GTK_SCALE(g_app.np_progress_scale), FALSE);
    gtk_box_pack_start(GTK_BOX(seek_box), g_app.np_progress_scale, FALSE, FALSE, 0);

    GtkWidget *time_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    g_app.np_time_lbl = gtk_label_new("0:00");
    g_app.np_time_tot = gtk_label_new("0:00");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_time_lbl), "status-lbl");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_time_tot), "status-lbl");
    gtk_box_pack_start(GTK_BOX(time_row), g_app.np_time_lbl, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(time_row), g_app.np_time_tot, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(seek_box), time_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pl_box), seek_box, FALSE, FALSE, 0);

    /* Big Transport Controls */
    GtkWidget *np_ctrls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_halign(np_ctrls, GTK_ALIGN_CENTER);
    g_app.shuffle_btn = gtk_button_new_with_label("⇄");
    GtkWidget *np_prev = gtk_button_new();
    g_app.np_play_btn = gtk_button_new();
    GtkWidget *np_next = gtk_button_new();
    g_app.repeat_btn = gtk_button_new_with_label("↻");
    set_btn_icon(np_prev, "media-skip-backward-symbolic", 28);
    set_btn_icon(g_app.np_play_btn, "media-playback-start-symbolic", 32);
    set_btn_icon(np_next, "media-skip-forward-symbolic", 28);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.shuffle_btn), "np-ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_prev), "np-ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_play_btn), "np-play-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_next), "np-ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.repeat_btn), "np-ctrl-btn");
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.shuffle_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), np_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.np_play_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), np_next, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.repeat_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pl_box), np_ctrls, FALSE, FALSE, 8);
    gtk_stack_add_named(GTK_STACK(g_app.np_stack), pl_box, "player");

    /* Bottom Action Dock (Player | Lyrics | Queue | EQ) */
    GtkWidget *np_dock = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_margin_start(np_dock, 20);
    gtk_widget_set_margin_end(np_dock, 20);
    gtk_widget_set_margin_top(np_dock, 8);
    gtk_widget_set_margin_bottom(np_dock, 16);
    GtkWidget *np_t_player = gtk_button_new_with_label("Player");
    GtkWidget *np_t_lyrics = gtk_button_new_with_label("Lyrics");
    GtkWidget *np_t_queue = gtk_button_new_with_label("Queue");
    GtkWidget *np_t_eq = gtk_button_new_with_label("EQ");
    g_app.np_dock_btns[0] = np_t_player;
    g_app.np_dock_btns[1] = np_t_lyrics;
    g_app.np_dock_btns[2] = np_t_queue;
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_player), "sub-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_player), "sub-active");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_lyrics), "sub-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_queue), "sub-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_eq), "sub-btn");
    g_signal_connect(np_t_eq, "clicked", G_CALLBACK(on_np_open_eq), NULL);
    gtk_box_pack_start(GTK_BOX(np_dock), np_t_player, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(np_dock), np_t_lyrics, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(np_dock), np_t_queue, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(np_dock), np_t_eq, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(np_root), np_dock, FALSE, FALSE, 0);

    /* Sub-tab 2: Lyrics */
    GtkWidget *lyr_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    g_app.lyrics_hdr_lbl = gtk_label_new("Play a track to load lyrics");
    gtk_widget_set_margin_top(g_app.lyrics_hdr_lbl, 10);
    gtk_widget_set_margin_bottom(g_app.lyrics_hdr_lbl, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lyrics_hdr_lbl), "status-lbl");
    gtk_box_pack_start(GTK_BOX(lyr_box), g_app.lyrics_hdr_lbl, FALSE, FALSE, 0);

    g_app.lyrics_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(g_app.lyrics_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.lyrics_list = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.lyrics_list), TRUE);
    g_signal_connect(g_app.lyrics_list, "row-activated", G_CALLBACK(on_lyric_row_clicked), NULL);
    gtk_container_add(GTK_CONTAINER(g_app.lyrics_scroll), g_app.lyrics_list);
    gtk_box_pack_start(GTK_BOX(lyr_box), g_app.lyrics_scroll, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(g_app.np_stack), lyr_box, "lyrics");

    /* Sub-tab 3: Queue */
    GtkWidget *q_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *q_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(q_hdr, 12);
    gtk_widget_set_margin_end(q_hdr, 12);
    gtk_widget_set_margin_top(q_hdr, 8);
    gtk_widget_set_margin_bottom(q_hdr, 4);
    g_app.queue_hdr_lbl = gtk_label_new("Queue (0 tracks)");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.queue_hdr_lbl), "track-sub");
    gtk_box_pack_start(GTK_BOX(q_hdr), g_app.queue_hdr_lbl, TRUE, TRUE, 0);
    GtkWidget *q_clr = gtk_button_new_with_label("Clear");
    gtk_style_context_add_class(gtk_widget_get_style_context(q_clr), "q-btn");
    g_signal_connect(q_clr, "clicked", G_CALLBACK(on_queue_clear), NULL);
    gtk_box_pack_end(GTK_BOX(q_hdr), q_clr, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(q_box), q_hdr, FALSE, FALSE, 0);

    GtkWidget *q_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(q_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.queue_list = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.queue_list), TRUE);
    g_signal_connect(g_app.queue_list, "row-activated", G_CALLBACK(on_queue_row_clicked), NULL);
    gtk_container_add(GTK_CONTAINER(q_scroll), g_app.queue_list);
    gtk_box_pack_start(GTK_BOX(q_box), q_scroll, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(g_app.np_stack), q_box, "queue");
    gtk_stack_add_named(GTK_STACK(g_app.main_stack), np_root, "now_playing");

    /* ==================== PAGE 4: EXTRAS (ACCOUNT/SCROBBLE/EQ) ==================== */
    GtkWidget *ex_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *ex_top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_top), "mono-top");
    gtk_widget_set_margin_start(ex_top, 12);
    gtk_widget_set_margin_end(ex_top, 12);
    gtk_widget_set_margin_top(ex_top, 10);
    gtk_widget_set_margin_bottom(ex_top, 10);

    GtkWidget *ex_back = gtk_button_new_with_label("← Back");
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_back), "tab-btn");
    g_signal_connect(ex_back, "clicked", G_CALLBACK(on_close_extras), NULL);
    gtk_box_pack_start(GTK_BOX(ex_top), ex_back, FALSE, FALSE, 0);

    GtkWidget *ex_t_acc = gtk_button_new_with_label("Account");
    GtkWidget *ex_t_scr = gtk_button_new_with_label("Scrobble");
    GtkWidget *ex_t_eq = gtk_button_new_with_label("Equalizer");
    g_app.extras_tab_btns[0] = ex_t_acc;
    g_app.extras_tab_btns[1] = ex_t_scr;
    g_app.extras_tab_btns[2] = ex_t_eq;
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_t_acc), "sub-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_t_acc), "sub-active");
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_t_scr), "sub-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(ex_t_eq), "sub-btn");
    gtk_box_pack_start(GTK_BOX(ex_top), ex_t_acc, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(ex_top), ex_t_scr, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(ex_top), ex_t_eq, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(ex_root), ex_top, FALSE, FALSE, 0);

    g_app.extras_stack = gtk_stack_new();
    GtkWidget *ex_sc1 = gtk_scrolled_window_new(NULL, NULL);
    g_app.acc_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(g_app.acc_box, 16);
    gtk_widget_set_margin_end(g_app.acc_box, 16);
    gtk_widget_set_margin_top(g_app.acc_box, 16);
    gtk_container_add(GTK_CONTAINER(ex_sc1), g_app.acc_box);
    gtk_stack_add_named(GTK_STACK(g_app.extras_stack), ex_sc1, "account");

    GtkWidget *ex_sc2 = gtk_scrolled_window_new(NULL, NULL);
    g_app.scr_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(g_app.scr_box, 16);
    gtk_widget_set_margin_end(g_app.scr_box, 16);
    gtk_widget_set_margin_top(g_app.scr_box, 16);
    gtk_container_add(GTK_CONTAINER(ex_sc2), g_app.scr_box);
    gtk_stack_add_named(GTK_STACK(g_app.extras_stack), ex_sc2, "scrobble");

    GtkWidget *ex_sc3 = gtk_scrolled_window_new(NULL, NULL);
    g_app.eq_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(g_app.eq_box, 16);
    gtk_widget_set_margin_end(g_app.eq_box, 16);
    gtk_widget_set_margin_top(g_app.eq_box, 16);
    gtk_container_add(GTK_CONTAINER(ex_sc3), g_app.eq_box);
    gtk_stack_add_named(GTK_STACK(g_app.extras_stack), ex_sc3, "eq");

    g_signal_connect(ex_t_acc, "clicked", G_CALLBACK(on_extras_subtab), (gpointer)"account");
    g_signal_connect(ex_t_scr, "clicked", G_CALLBACK(on_extras_subtab), (gpointer)"scrobble");
    g_signal_connect(ex_t_eq, "clicked", G_CALLBACK(on_extras_subtab), (gpointer)"eq");

    gtk_box_pack_start(GTK_BOX(ex_root), g_app.extras_stack, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(g_app.main_stack), ex_root, "extras");

    /* Signals */
    g_signal_connect(g_app.search_entry, "activate", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(go_btn, "clicked", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(b_home, "clicked", G_CALLBACK(on_tab_home), NULL);
    g_signal_connect(b_search, "clicked", G_CALLBACK(on_tab_search), NULL);
    g_signal_connect(b_lib, "clicked", G_CALLBACK(on_tab_library), NULL);
    g_signal_connect(expand_btn, "clicked", G_CALLBACK(on_open_np), NULL);
    g_signal_connect(g_app.play_btn, "clicked", G_CALLBACK(on_play_pause), NULL);
    g_signal_connect(prev_btn, "clicked", G_CALLBACK(on_prev), NULL);
    g_signal_connect(next_btn, "clicked", G_CALLBACK(on_next), NULL);
    g_signal_connect(g_app.progress_scale, "change-value", G_CALLBACK(on_seek_change), NULL);

    g_signal_connect(np_t_player, "clicked", G_CALLBACK(on_np_subtab), (gpointer)"player");
    g_signal_connect(np_t_lyrics, "clicked", G_CALLBACK(on_np_subtab), (gpointer)"lyrics");
    g_signal_connect(np_t_queue, "clicked", G_CALLBACK(on_np_subtab), (gpointer)"queue");
    g_signal_connect(g_app.np_play_btn, "clicked", G_CALLBACK(on_play_pause), NULL);
    g_signal_connect(np_prev, "clicked", G_CALLBACK(on_prev), NULL);
    g_signal_connect(np_next, "clicked", G_CALLBACK(on_next), NULL);
    g_signal_connect(g_app.shuffle_btn, "clicked", G_CALLBACK(on_shuffle_toggle), NULL);
    g_signal_connect(g_app.repeat_btn, "clicked", G_CALLBACK(on_repeat_toggle), NULL);
    g_signal_connect(g_app.np_progress_scale, "change-value", G_CALLBACK(on_seek_change), NULL);

    update_quality_ui(&g_app);
    refresh_queue_ui(&g_app);
    rebuild_sub_bar(&g_app);
    mpris_init();

    g_timeout_add(300, on_tick, NULL);
    gtk_widget_show_all(g_app.window);
    on_tab_home(NULL, NULL);

    gtk_main();

    gst_element_set_state(g_app.playbin, GST_STATE_NULL);
    gst_object_unref(g_app.playbin);
    mono_linux_free(g_app.core);
    g_free(g_app.data_dir);
    return 0;
}
