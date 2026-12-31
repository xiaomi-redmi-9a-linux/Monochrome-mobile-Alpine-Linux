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
extern char* mono_linux_search(MonoLinuxHandle *handle, const char *query);
extern char* mono_linux_home_songs(MonoLinuxHandle *handle);
extern char* mono_linux_liked_tracks(MonoLinuxHandle *handle);
extern int mono_linux_toggle_like(MonoLinuxHandle *handle, const char *track_json);
extern int mono_linux_is_liked(MonoLinuxHandle *handle, const char *track_id);
extern char* mono_linux_resolve_stream(MonoLinuxHandle *handle, const char *track_id, const char *quality);
extern char* mono_linux_fetch_lyrics(MonoLinuxHandle *handle, const char *track_json);
extern uint8_t* mono_linux_fetch_url(const char *url, size_t *out_len);
extern void mono_linux_free_bytes(uint8_t *ptr, size_t len);
extern void mono_linux_set_challenge_cb(void (*cb)(int));
extern void mono_linux_submit_token(MonoLinuxHandle *handle, const char *token);
extern void mono_linux_challenge_error(MonoLinuxHandle *handle);

/* --- Minimal JSON helpers for mono_core responses --- */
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

static GPtrArray* parse_tracks_json(const char *json) {
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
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

typedef struct {
    MonoLinuxHandle *core;
    char *data_dir;
    GtkWidget *window;
    GtkWidget *main_stack;

    /* Browse page */
    GtkWidget *search_entry;
    GtkWidget *search_box;
    GtkWidget *list_box;
    GtkWidget *status_lbl;
    GtkWidget *quality_btn;
    GtkWidget *art_img;
    GtkWidget *np_title;
    GtkWidget *np_artist;
    GtkWidget *play_btn;
    GtkWidget *progress_scale;
    GtkWidget *time_lbl;

    /* Now Playing page */
    GtkWidget *np_stack;
    GtkWidget *np_like_btn;
    GtkWidget *np_quality_lbl;
    GtkWidget *np_big_art;
    GtkWidget *np_big_title;
    GtkWidget *np_big_artist;
    GtkWidget *np_big_album;
    GtkWidget *np_progress_scale;
    GtkWidget *np_time_lbl;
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

    /* Playback state */
    GstElement *playbin;
    gboolean is_playing;
    gboolean sync_scales;
    int current_tab; /* 0=Search, 1=Discover, 2=Liked */
    int quality_idx; /* 0=low, 1=high, 2=lossless */
    gboolean shuffle;
    int repeat_mode; /* 0=off, 1=all, 2=one */
    GPtrArray *tracks;
    GPtrArray *queue;
    int queue_idx;
    guint play_seq;
    GtkWidget *challenge_win;
} AppState;

static AppState g_app;

static const char *QUALITY_PARAMS[] = { "low", "high", "lossless" };
static const char *QUALITY_LABELS[] = { "Data saver", "High", "Lossless" };

static void load_quality_pref(AppState *app) {
    app->quality_idx = 1; /* default High */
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

static void on_browse_row_clicked(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    AppState *app = (AppState*)user_data;
    int idx = gtk_list_box_row_get_index(row);
    if (!app->tracks || idx < 0 || idx >= (int)app->tracks->len) return;

    if (app->queue) g_ptr_array_unref(app->queue);
    app->queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    for (guint i = 0; i < app->tracks->len; i++) {
        TrackItem *t = (TrackItem*)g_ptr_array_index(app->tracks, i);
        g_ptr_array_add(app->queue, track_dup(t));
    }
    play_queue_at(app, idx);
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

static void populate_tracks(AppState *app, GPtrArray *arr) {
    clear_container(app->list_box);
    if (app->tracks) g_ptr_array_unref(app->tracks);
    app->tracks = arr;

    if (arr->len == 0) {
        GtkWidget *lbl = gtk_label_new("No tracks found.");
        gtk_widget_set_margin_top(lbl, 24);
        gtk_widget_set_margin_bottom(lbl, 24);
        gtk_container_add(GTK_CONTAINER(app->list_box), lbl);
        gtk_widget_show_all(app->list_box);
        return;
    }

    for (guint i = 0; i < arr->len; i++) {
        TrackItem *t = (TrackItem*)g_ptr_array_index(arr, i);
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_start(row_box, 12);
        gtk_widget_set_margin_end(row_box, 8);
        gtk_widget_set_margin_top(row_box, 10);
        gtk_widget_set_margin_bottom(row_box, 10);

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

        GtkWidget *q_btn = gtk_button_new_with_label("+Q");
        gtk_style_context_add_class(gtk_widget_get_style_context(q_btn), "q-btn");
        g_signal_connect(q_btn, "clicked", G_CALLBACK(on_add_queue_clicked), t);
        gtk_box_pack_end(GTK_BOX(row_box), q_btn, FALSE, FALSE, 0);

        int liked = mono_linux_is_liked(app->core, t->id);
        GtkWidget *like_btn = gtk_button_new_with_label(liked ? "♥" : "♡");
        gtk_style_context_add_class(gtk_widget_get_style_context(like_btn), "like-btn");
        g_signal_connect(like_btn, "clicked", G_CALLBACK(on_like_clicked), t);
        gtk_box_pack_end(GTK_BOX(row_box), like_btn, FALSE, FALSE, 0);

        gtk_container_add(GTK_CONTAINER(app->list_box), row_box);
    }
    gtk_widget_show_all(app->list_box);
}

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

        char *t_str = ((int)i == app->queue_idx)
            ? g_strdup_printf("▶  %s", t->title)
            : g_strdup(t->title);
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

typedef struct {
    AppState *app;
    GPtrArray *tracks;
    char *status;
} LoadResult;

static gboolean on_load_done(gpointer data) {
    LoadResult *r = (LoadResult*)data;
    if (r->status) {
        gtk_label_set_text(GTK_LABEL(r->app->status_lbl), r->status);
        g_free(r->status);
    }
    if (r->tracks) populate_tracks(r->app, r->tracks);
    g_free(r);
    return FALSE;
}

static gpointer search_worker(gpointer data) {
    char *query = (char*)data;
    char *json = mono_linux_search(g_app.core, query);
    GPtrArray *arr = parse_tracks_json(json);
    mono_linux_free_str(json);
    g_free(query);

    LoadResult *r = g_new0(LoadResult, 1);
    r->app = &g_app;
    r->tracks = arr;
    r->status = g_strdup_printf("Search: %u tracks", arr->len);
    g_idle_add(on_load_done, r);
    return NULL;
}

static gpointer home_worker(gpointer data) {
    g_usleep(400000);
    char *json = mono_linux_home_songs(g_app.core);
    GPtrArray *arr = parse_tracks_json(json);
    mono_linux_free_str(json);
    LoadResult *r = g_new0(LoadResult, 1);
    r->app = &g_app;
    r->tracks = arr;
    r->status = g_strdup_printf("Discover: %u tracks", arr->len);
    g_idle_add(on_load_done, r);
    return NULL;
}

static void load_liked(AppState *app) {
    char *json = mono_linux_liked_tracks(app->core);
    GPtrArray *arr = parse_tracks_json(json);
    mono_linux_free_str(json);
    char *st = g_strdup_printf("Liked: %u tracks", arr->len);
    gtk_label_set_text(GTK_LABEL(app->status_lbl), st);
    g_free(st);
    populate_tracks(app, arr);
}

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
                    GdkPixbuf *small = gdk_pixbuf_scale_simple(pb, 68, 68, GDK_INTERP_BILINEAR);
                    gtk_image_set_from_pixbuf(GTK_IMAGE(g_app.art_img), small);
                    g_object_unref(small);

                    GdkPixbuf *big = gdk_pixbuf_scale_simple(pb, 260, 260, GDK_INTERP_BILINEAR);
                    gtk_image_set_from_pixbuf(GTK_IMAGE(g_app.np_big_art), big);
                    g_object_unref(big);
                }
            }
            g_object_unref(loader);
        }
        if (sr->url && sr->url[0]) {
            gst_element_set_state(g_app.playbin, GST_STATE_NULL);
            g_object_set(g_app.playbin, "uri", sr->url, NULL);
            gst_element_set_state(g_app.playbin, GST_STATE_PLAYING);
            g_app.is_playing = TRUE;
            gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "⏸");
            gtk_button_set_label(GTK_BUTTON(g_app.np_play_btn), "⏸");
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

    if (req->artwork && strncmp(req->artwork, "http", 4) == 0) {
        sr->art_bytes = mono_linux_fetch_url(req->artwork, &sr->art_len);
    }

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
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Searching...");
    g_thread_new("mono-search", search_worker, g_strdup(q));
}

static void on_tab_search(GtkButton *b, gpointer d) {
    g_app.current_tab = 0;
    gtk_widget_show(g_app.search_box);
}
static void on_tab_home(GtkButton *b, gpointer d) {
    g_app.current_tab = 1;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Loading Discover...");
    g_thread_new("mono-home", home_worker, NULL);
}
static void on_tab_liked(GtkButton *b, gpointer d) {
    g_app.current_tab = 2;
    load_liked(&g_app);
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
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.np_stack), (const char*)name);
}

static void on_play_pause(GtkButton *b, gpointer d) {
    if (g_app.is_playing) {
        gst_element_set_state(g_app.playbin, GST_STATE_PAUSED);
        g_app.is_playing = FALSE;
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "▶");
        gtk_button_set_label(GTK_BUTTON(g_app.np_play_btn), "▶");
    } else if (g_app.queue_idx >= 0) {
        gst_element_set_state(g_app.playbin, GST_STATE_PLAYING);
        g_app.is_playing = TRUE;
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "⏸");
        gtk_button_set_label(GTK_BUTTON(g_app.np_play_btn), "⏸");
    }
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
        gtk_button_set_label(b, "🔁");
        gtk_style_context_remove_class(ctx, "ctrl-active");
    } else if (g_app.repeat_mode == 1) {
        gtk_button_set_label(b, "🔁 All");
        gtk_style_context_add_class(ctx, "ctrl-active");
    } else {
        gtk_button_set_label(b, "🔂 1");
        gtk_style_context_add_class(ctx, "ctrl-active");
    }
}

static void on_prev(GtkButton *b, gpointer d) {
    if (!g_app.queue || g_app.queue->len == 0) return;
    if (g_app.queue_idx > 0) {
        play_queue_at(&g_app, g_app.queue_idx - 1);
    } else if (g_app.repeat_mode == 1) {
        play_queue_at(&g_app, (int)g_app.queue->len - 1);
    }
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
            char buf[32];
            snprintf(buf, sizeof(buf), "%d:%02d / %d:%02d", ps / 60, ps % 60, ds / 60, ds % 60);
            gtk_label_set_text(GTK_LABEL(g_app.time_lbl), buf);
            gtk_label_set_text(GTK_LABEL(g_app.np_time_lbl), buf);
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
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "▶");
        gtk_button_set_label(GTK_BUTTON(g_app.np_play_btn), "▶");
    }
    return TRUE;
}

static void apply_css(void) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, .mono-bg { background-color: #0a0a0a; color: #f2f2f2; }"
        "headerbar, .mono-top { background-color: #111111; border-bottom: 1px solid #262626; }"
        ".mono-title { font-size: 20px; font-weight: bold; color: #ffffff; }"
        ".tab-btn { background: #1c1c1c; color: #cccccc; border: 1px solid #2e2e2e; border-radius: 8px; padding: 9px 12px; font-size: 14px; font-weight: 600; }"
        ".tab-btn:active, .tab-btn:hover { background: #ffffff; color: #0a0a0a; }"
        ".qual-btn { background: #1b2420; color: #8de6b8; border: 1px solid #2e4a3d; border-radius: 8px; padding: 5px 10px; font-size: 12px; font-weight: 600; }"
        "entry { background: #181818; color: #ffffff; border: 1px solid #333333; border-radius: 8px; padding: 10px; font-size: 16px; }"
        "list, row { background-color: #0a0a0a; border-bottom: 1px solid #1c1c1c; }"
        "row:selected { background-color: #1f1f1f; }"
        ".track-title { font-size: 16px; font-weight: 600; color: #ffffff; }"
        ".queue-active { font-size: 16px; font-weight: bold; color: #8de6b8; }"
        ".track-sub { font-size: 13px; color: #999999; }"
        ".big-title { font-size: 22px; font-weight: bold; color: #ffffff; }"
        ".big-sub { font-size: 15px; color: #bbbbbb; }"
        ".like-btn { background: transparent; color: #cccccc; border: none; font-size: 20px; padding: 6px 8px; }"
        ".q-btn { background: #1e1e1e; color: #cccccc; border: 1px solid #333333; border-radius: 6px; font-size: 12px; padding: 4px 8px; }"
        ".player-bar { background-color: #141414; border-top: 1px solid #2c2c2c; padding: 10px; }"
        ".ctrl-btn { background: #222222; color: #ffffff; border-radius: 22px; min-width: 48px; min-height: 44px; font-size: 16px; border: 1px solid #3a3a3a; }"
        ".ctrl-active { background: #294a39; color: #8de6b8; border-color: #4f8a6b; }"
        ".play-btn { background: #ffffff; color: #0a0a0a; border-radius: 24px; min-width: 54px; min-height: 48px; font-size: 20px; font-weight: bold; }"
        ".lyric-line { font-size: 17px; color: #777777; }"
        ".lyric-active { font-size: 20px; font-weight: bold; color: #ffffff; }"
        ".status-lbl { font-size: 12px; color: #888888; }",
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
    g_app.queue = g_ptr_array_new_with_free_func((GDestroyNotify)track_free);
    g_app.queue_idx = -1;
    g_app.active_lyric_idx = -1;

    g_app.playbin = gst_element_factory_make("playbin", "mono-playbin");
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
    gtk_stack_set_transition_type(GTK_STACK(g_app.main_stack), GTK_STACK_TRANSITION_TYPE_SLIDE_UP_DOWN);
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
    gtk_box_pack_start(GTK_BOX(top), hdr, FALSE, FALSE, 0);

    GtkWidget *tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *b_search = gtk_button_new_with_label("Search");
    GtkWidget *b_home = gtk_button_new_with_label("Discover");
    GtkWidget *b_liked = gtk_button_new_with_label("Liked");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_search), "tab-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_home), "tab-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_liked), "tab-btn");
    gtk_box_pack_start(GTK_BOX(tabs), b_search, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tabs), b_home, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tabs), b_liked, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(top), tabs, FALSE, FALSE, 0);

    g_app.search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.search_entry), "Search tracks, artists, albums...");
    GtkWidget *go_btn = gtk_button_new_with_label("Go");
    gtk_style_context_add_class(gtk_widget_get_style_context(go_btn), "tab-btn");
    gtk_box_pack_start(GTK_BOX(g_app.search_box), g_app.search_entry, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(g_app.search_box), go_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), g_app.search_box, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(browse_root), top, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.list_box = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.list_box), TRUE);
    g_signal_connect(g_app.list_box, "row-activated", G_CALLBACK(on_browse_row_clicked), &g_app);
    gtk_container_add(GTK_CONTAINER(scroll), g_app.list_box);
    gtk_box_pack_start(GTK_BOX(browse_root), scroll, TRUE, TRUE, 0);

    /* Bottom mini-player bar */
    GtkWidget *pbar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(pbar), "player-bar");

    GtkWidget *pinfo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    g_app.art_img = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(g_app.art_img, 68, 68);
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

    GtkWidget *expand_btn = gtk_button_new_with_label("▲");
    GtkWidget *prev_btn = gtk_button_new_with_label("⏮");
    g_app.play_btn = gtk_button_new_with_label("▶");
    GtkWidget *next_btn = gtk_button_new_with_label("⏭");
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
    gtk_box_pack_end(GTK_BOX(browse_root), pbar, FALSE, FALSE, 0);

    gtk_stack_add_named(GTK_STACK(g_app.main_stack), browse_root, "browse");

    /* ==================== PAGE 2: NOW PLAYING ==================== */
    GtkWidget *np_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    GtkWidget *np_top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(np_top), "mono-top");
    gtk_widget_set_margin_start(np_top, 12);
    gtk_widget_set_margin_end(np_top, 12);
    gtk_widget_set_margin_top(np_top, 10);
    gtk_widget_set_margin_bottom(np_top, 10);

    GtkWidget *back_btn = gtk_button_new_with_label("↓ Back");
    gtk_style_context_add_class(gtk_widget_get_style_context(back_btn), "tab-btn");
    g_signal_connect(back_btn, "clicked", G_CALLBACK(on_close_np), NULL);
    gtk_box_pack_start(GTK_BOX(np_top), back_btn, FALSE, FALSE, 0);

    GtkWidget *np_t_player = gtk_button_new_with_label("Player");
    GtkWidget *np_t_lyrics = gtk_button_new_with_label("Lyrics");
    GtkWidget *np_t_queue = gtk_button_new_with_label("Queue");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_player), "tab-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_lyrics), "tab-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_t_queue), "tab-btn");
    gtk_box_pack_start(GTK_BOX(np_top), np_t_player, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(np_top), np_t_lyrics, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(np_top), np_t_queue, TRUE, TRUE, 0);

    g_app.np_like_btn = gtk_button_new_with_label("♡");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_like_btn), "like-btn");
    g_signal_connect(g_app.np_like_btn, "clicked", G_CALLBACK(on_np_like_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(np_top), g_app.np_like_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_root), np_top, FALSE, FALSE, 0);

    g_app.np_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_app.np_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_box_pack_start(GTK_BOX(np_root), g_app.np_stack, TRUE, TRUE, 0);

    /* Sub-tab 1: Player */
    GtkWidget *pl_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(pl_box, 24);
    gtk_widget_set_margin_end(pl_box, 24);
    gtk_widget_set_margin_top(pl_box, 24);
    gtk_widget_set_margin_bottom(pl_box, 24);

    g_app.np_big_art = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(g_app.np_big_art, 260, 260);
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_big_art, FALSE, FALSE, 12);

    g_app.np_big_title = gtk_label_new("Not Playing");
    gtk_label_set_line_wrap(GTK_LABEL(g_app.np_big_title), TRUE);
    gtk_label_set_justify(GTK_LABEL(g_app.np_big_title), GTK_JUSTIFY_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_title), "big-title");
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_big_title, FALSE, FALSE, 0);

    g_app.np_big_artist = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_big_artist), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_artist), "big-sub");
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_big_artist, FALSE, FALSE, 0);

    g_app.np_big_album = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(g_app.np_big_album), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_big_album), "track-sub");
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_big_album, FALSE, FALSE, 0);

    g_app.np_quality_lbl = gtk_label_new("High");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_quality_lbl), "status-lbl");
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_quality_lbl, FALSE, FALSE, 0);

    g_app.np_progress_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 1.0, 0.01);
    gtk_scale_set_draw_value(GTK_SCALE(g_app.np_progress_scale), FALSE);
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_progress_scale, FALSE, FALSE, 4);

    g_app.np_time_lbl = gtk_label_new("0:00 / 0:00");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_time_lbl), "status-lbl");
    gtk_box_pack_start(GTK_BOX(pl_box), g_app.np_time_lbl, FALSE, FALSE, 0);

    GtkWidget *np_ctrls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(np_ctrls, GTK_ALIGN_CENTER);
    g_app.shuffle_btn = gtk_button_new_with_label("🔀");
    GtkWidget *np_prev = gtk_button_new_with_label("⏮");
    g_app.np_play_btn = gtk_button_new_with_label("▶");
    GtkWidget *np_next = gtk_button_new_with_label("⏭");
    g_app.repeat_btn = gtk_button_new_with_label("🔁");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.shuffle_btn), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_prev), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.np_play_btn), "play-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(np_next), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.repeat_btn), "ctrl-btn");
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.shuffle_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), np_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.np_play_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), np_next, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(np_ctrls), g_app.repeat_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pl_box), np_ctrls, FALSE, FALSE, 12);

    gtk_stack_add_named(GTK_STACK(g_app.np_stack), pl_box, "player");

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

    /* Signals */
    g_signal_connect(g_app.search_entry, "activate", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(go_btn, "clicked", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(b_search, "clicked", G_CALLBACK(on_tab_search), NULL);
    g_signal_connect(b_home, "clicked", G_CALLBACK(on_tab_home), NULL);
    g_signal_connect(b_liked, "clicked", G_CALLBACK(on_tab_liked), NULL);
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

    g_timeout_add(300, on_tick, NULL);
    gtk_widget_show_all(g_app.window);
    g_thread_new("mono-home", home_worker, NULL);

    gtk_main();

    gst_element_set_state(g_app.playbin, GST_STATE_NULL);
    gst_object_unref(g_app.playbin);
    mono_linux_free(g_app.core);
    g_free(g_app.data_dir);
    return 0;
}
