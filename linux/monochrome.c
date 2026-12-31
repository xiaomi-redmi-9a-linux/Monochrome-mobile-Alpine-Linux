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
extern char* mono_linux_resolve_stream(MonoLinuxHandle *handle, const char *track_id, const char *quality);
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
    MonoLinuxHandle *core;
    GtkWidget *window;
    GtkWidget *search_entry;
    GtkWidget *list_box;
    GtkWidget *status_lbl;
    GtkWidget *art_img;
    GtkWidget *np_title;
    GtkWidget *np_artist;
    GtkWidget *play_btn;
    GtkWidget *progress_scale;
    GtkWidget *time_lbl;

    GstElement *playbin;
    gboolean is_playing;
    gboolean seeking;
    int current_tab; /* 0=Search, 1=Home, 2=Liked */
    GPtrArray *tracks;
    int current_idx;
    guint play_seq;
    GtkWidget *challenge_win;
} AppState;

static AppState g_app;

static void clear_list(AppState *app) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(app->list_box));
    for (GList *l = children; l; l = l->next)
        gtk_widget_destroy(GTK_WIDGET(l->data));
    g_list_free(children);
}

static void play_track_at(AppState *app, int idx);

static gboolean on_row_activated_idle(gpointer data) { return FALSE; }

static void on_row_clicked(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    AppState *app = (AppState*)user_data;
    int idx = gtk_list_box_row_get_index(row);
    play_track_at(app, idx);
}

static void on_like_clicked(GtkButton *btn, gpointer user_data) {
    TrackItem *t = (TrackItem*)user_data;
    if (t && t->raw_json && t->raw_json[0] == '{') {
        mono_linux_toggle_like(g_app.core, t->raw_json);
        gtk_button_set_label(btn, "♥");
    }
}

static void populate_tracks(AppState *app, GPtrArray *arr) {
    clear_list(app);
    if (app->tracks) g_ptr_array_unref(app->tracks);
    app->tracks = arr;
    app->current_idx = -1;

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
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_set_margin_start(row_box, 12);
        gtk_widget_set_margin_end(row_box, 12);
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

        GtkWidget *like_btn = gtk_button_new_with_label("♡");
        gtk_style_context_add_class(gtk_widget_get_style_context(like_btn), "like-btn");
        g_signal_connect(like_btn, "clicked", G_CALLBACK(on_like_clicked), t);
        gtk_box_pack_end(GTK_BOX(row_box), like_btn, FALSE, FALSE, 0);

        gtk_container_add(GTK_CONTAINER(app->list_box), row_box);
    }
    gtk_widget_show_all(app->list_box);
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
                    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pb, 72, 72, GDK_INTERP_BILINEAR);
                    gtk_image_set_from_pixbuf(GTK_IMAGE(g_app.art_img), scaled);
                    g_object_unref(scaled);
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
            char *st = g_strdup_printf("Playing (%s)", (sr->format && sr->format[0]) ? sr->format : "stream");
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
} StreamReq;

static gpointer stream_worker(gpointer data) {
    StreamReq *req = (StreamReq*)data;
    char *json = mono_linux_resolve_stream(g_app.core, req->track_id, "HIGH");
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
    g_free(req);
    g_idle_add(on_stream_ready, sr);
    return NULL;
}

static void play_track_at(AppState *app, int idx) {
    if (!app->tracks || idx < 0 || idx >= (int)app->tracks->len) return;
    TrackItem *t = (TrackItem*)g_ptr_array_index(app->tracks, idx);
    app->current_idx = idx;
    app->play_seq++;

    gtk_label_set_text(GTK_LABEL(app->np_title), t->title);
    gtk_label_set_text(GTK_LABEL(app->np_artist), (t->artist && t->artist[0]) ? t->artist : "Unknown Artist");
    gtk_label_set_text(GTK_LABEL(app->status_lbl), "Resolving stream...");

    StreamReq *req = g_new0(StreamReq, 1);
    req->seq = app->play_seq;
    req->track_id = g_strdup(t->id);
    req->artwork = g_strdup(t->artwork);
    g_thread_new("mono-stream", stream_worker, req);
}

static void on_search_trigger(GtkWidget *w, gpointer user_data) {
    const char *q = gtk_entry_get_text(GTK_ENTRY(g_app.search_entry));
    if (!q || !*q) return;
    gtk_label_set_text(GTK_LABEL(g_app.status_lbl), "Searching...");
    g_thread_new("mono-search", search_worker, g_strdup(q));
}

static void on_tab_search(GtkButton *b, gpointer d) {
    g_app.current_tab = 0;
    gtk_widget_show(gtk_widget_get_parent(g_app.search_entry));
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

static void on_play_pause(GtkButton *b, gpointer d) {
    if (g_app.is_playing) {
        gst_element_set_state(g_app.playbin, GST_STATE_PAUSED);
        g_app.is_playing = FALSE;
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "▶");
    } else if (g_app.current_idx >= 0) {
        gst_element_set_state(g_app.playbin, GST_STATE_PLAYING);
        g_app.is_playing = TRUE;
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "⏸");
    }
}

static void on_prev(GtkButton *b, gpointer d) {
    if (g_app.current_idx > 0) play_track_at(&g_app, g_app.current_idx - 1);
}

static void on_next(GtkButton *b, gpointer d) {
    if (g_app.tracks && g_app.current_idx + 1 < (int)g_app.tracks->len)
        play_track_at(&g_app, g_app.current_idx + 1);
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

static gboolean on_tick(gpointer d) {
    if (g_app.playbin && g_app.is_playing) {
        gint64 pos = 0, dur = 0;
        if (gst_element_query_position(g_app.playbin, GST_FORMAT_TIME, &pos) &&
            gst_element_query_duration(g_app.playbin, GST_FORMAT_TIME, &dur) && dur > 0) {
            gtk_range_set_value(GTK_RANGE(g_app.progress_scale), (double)pos / (double)dur);
            int ps = (int)(pos / GST_SECOND), ds = (int)(dur / GST_SECOND);
            char buf[32];
            snprintf(buf, sizeof(buf), "%d:%02d / %d:%02d", ps / 60, ps % 60, ds / 60, ds % 60);
            gtk_label_set_text(GTK_LABEL(g_app.time_lbl), buf);
        }
    }
    return TRUE;
}

static gboolean on_gst_bus(GstBus *bus, GstMessage *msg, gpointer d) {
    if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
        on_next(NULL, NULL);
    } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        GError *err = NULL;
        gst_message_parse_error(msg, &err, NULL);
        if (err) {
            gtk_label_set_text(GTK_LABEL(g_app.status_lbl), err->message);
            g_error_free(err);
        }
        g_app.is_playing = FALSE;
        gtk_button_set_label(GTK_BUTTON(g_app.play_btn), "▶");
    }
    return TRUE;
}

static void apply_css(void) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, .mono-bg { background-color: #0a0a0a; color: #f2f2f2; }"
        "headerbar, .mono-top { background-color: #111111; border-bottom: 1px solid #262626; }"
        ".mono-title { font-size: 20px; font-weight: bold; color: #ffffff; }"
        ".tab-btn { background: #1c1c1c; color: #cccccc; border: 1px solid #2e2e2e; border-radius: 8px; padding: 10px 14px; font-size: 15px; font-weight: 600; }"
        ".tab-btn:active, .tab-btn:hover { background: #ffffff; color: #0a0a0a; }"
        "entry { background: #181818; color: #ffffff; border: 1px solid #333333; border-radius: 8px; padding: 10px; font-size: 16px; }"
        "list, row { background-color: #0a0a0a; border-bottom: 1px solid #1c1c1c; }"
        "row:selected { background-color: #1f1f1f; }"
        ".track-title { font-size: 16px; font-weight: 600; color: #ffffff; }"
        ".track-sub { font-size: 13px; color: #999999; }"
        ".like-btn { background: transparent; color: #cccccc; border: none; font-size: 20px; padding: 6px 10px; }"
        ".player-bar { background-color: #141414; border-top: 1px solid #2c2c2c; padding: 10px; }"
        ".ctrl-btn { background: #222222; color: #ffffff; border-radius: 22px; min-width: 48px; min-height: 44px; font-size: 18px; border: 1px solid #3a3a3a; }"
        ".play-btn { background: #ffffff; color: #0a0a0a; border-radius: 24px; min-width: 54px; min-height: 48px; font-size: 20px; font-weight: bold; }"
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
    if (state == 1 || state == 2) {
        show_challenge_window();
    } else if (state == 0 || state == 3) {
        close_challenge_win();
    }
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
    char *data_dir = g_build_filename(home, ".local", "share", "monochrome", NULL);
    mono_linux_set_challenge_cb(on_core_challenge);
    g_app.core = mono_linux_init(data_dir);
    g_free(data_dir);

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

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(g_app.window), root);

    /* Top bar + tabs */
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

    GtkWidget *sbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.search_entry), "Search tracks, artists, albums...");
    GtkWidget *go_btn = gtk_button_new_with_label("Go");
    gtk_style_context_add_class(gtk_widget_get_style_context(go_btn), "tab-btn");
    gtk_box_pack_start(GTK_BOX(sbox), g_app.search_entry, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(sbox), go_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), sbox, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(root), top, FALSE, FALSE, 0);

    /* Scrollable track list */
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.list_box = gtk_list_box_new();
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(g_app.list_box), TRUE);
    g_signal_connect(g_app.list_box, "row-activated", G_CALLBACK(on_row_clicked), &g_app);
    gtk_container_add(GTK_CONTAINER(scroll), g_app.list_box);
    gtk_box_pack_start(GTK_BOX(root), scroll, TRUE, TRUE, 0);

    /* Bottom player bar */
    GtkWidget *pbar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(pbar), "player-bar");

    GtkWidget *pinfo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    g_app.art_img = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(g_app.art_img, 72, 72);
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

    GtkWidget *prev_btn = gtk_button_new_with_label("⏮");
    g_app.play_btn = gtk_button_new_with_label("▶");
    GtkWidget *next_btn = gtk_button_new_with_label("⏭");
    gtk_style_context_add_class(gtk_widget_get_style_context(prev_btn), "ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.play_btn), "play-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(next_btn), "ctrl-btn");
    gtk_box_pack_end(GTK_BOX(pinfo), next_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pinfo), g_app.play_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pinfo), prev_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pbar), pinfo, FALSE, FALSE, 0);

    g_app.progress_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 1.0, 0.01);
    gtk_scale_set_draw_value(GTK_SCALE(g_app.progress_scale), FALSE);
    gtk_box_pack_start(GTK_BOX(pbar), g_app.progress_scale, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(root), pbar, FALSE, FALSE, 0);

    g_signal_connect(g_app.search_entry, "activate", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(go_btn, "clicked", G_CALLBACK(on_search_trigger), NULL);
    g_signal_connect(b_search, "clicked", G_CALLBACK(on_tab_search), NULL);
    g_signal_connect(b_home, "clicked", G_CALLBACK(on_tab_home), NULL);
    g_signal_connect(b_liked, "clicked", G_CALLBACK(on_tab_liked), NULL);
    g_signal_connect(g_app.play_btn, "clicked", G_CALLBACK(on_play_pause), NULL);
    g_signal_connect(prev_btn, "clicked", G_CALLBACK(on_prev), NULL);
    g_signal_connect(next_btn, "clicked", G_CALLBACK(on_next), NULL);
    g_signal_connect(g_app.progress_scale, "change-value", G_CALLBACK(on_seek_change), NULL);

    g_timeout_add(500, on_tick, NULL);
    gtk_widget_show_all(g_app.window);
    g_thread_new("mono-home", home_worker, NULL);

    gtk_main();

    gst_element_set_state(g_app.playbin, GST_STATE_NULL);
    gst_object_unref(g_app.playbin);
    mono_linux_free(g_app.core);
    return 0;
}
