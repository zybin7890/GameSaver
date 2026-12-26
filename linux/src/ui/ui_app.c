#include "ui_app.h"

#include "sv_agent_ipc.h"
#include "sv_backup.h"
#include "sv_cloud.h"
#include "sv_config.h"
#include "sv_gamedb.h"
#include "sv_i18n.h"
#include "sv_launcher.h"
#include "sv_log.h"
#include "sv_names.h"
#include "sv_poster.h"

#include <ctype.h>
#include <fcntl.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

typedef struct UiApp
{
    GtkWidget* window;
    GtkWidget* stack;
    GtkWidget* status_label;
    GtkWidget* agent_badge;

    // Library widgets
    GtkWidget* lib_search;
    GtkWidget* lib_sort;
    GtkWidget* lib_plat;
    GtkWidget* lib_installed_chk;
    GtkWidget* lib_view_btn;
    GtkWidget* lib_container_scroll;
    GtkWidget* lib_flow;
    GtkWidget* lib_list;
    GtkWidget* lib_content_stack;

    // History widgets
    GtkWidget* hist_games_list;
    GtkWidget* hist_vers_list;
    char       selected_hist_gid[ SV_MAX_ID ];

    // Custom games widgets
    GtkWidget* cust_title_entry;
    GtkWidget* cust_proc_entry;
    GtkWidget* cust_path_entry;
    GtkWidget* cust_list_box;

    // Cloud widgets
    GtkWidget* cloud_mode_combo;
    GtkWidget* cloud_gd_dir;
    GtkWidget* cloud_gd_chk;
    GtkWidget* cloud_od_dir;
    GtkWidget* cloud_od_chk;
    GtkWidget* cloud_wd_chk;
    GtkWidget* cloud_wd_url;
    GtkWidget* cloud_wd_user;
    GtkWidget* cloud_wd_pass;
    GtkWidget* cloud_status_lbl;

    // Settings / Agent widgets
    GtkWidget* set_agent_lbl;
    GtkWidget* set_lang_combo;
    GtkWidget* set_backup_dir;
    GtkWidget* set_max_spin;
    GtkWidget* set_autosync_chk;
    GtkWidget* set_allacct_chk;

    // Logs widgets
    GtkWidget* log_filter_combo;
    GtkWidget* log_text_view;

    // State
    SvConfig           cfg;
    SvLauncherInfo     launcher;
    SvGameDb           db;
    SvGameEntry*       custom_games;
    size_t             custom_count;
    SvDetectedGame*    games;
    size_t             game_count;
    SvBackupGameGroup* groups;
    size_t             group_count;

    int ipc_srv_fd;
} UiApp;

static const char* DARK_MICA_CSS =
    "window { background-color: #0C0F16; color: #F1F5F9; font-family: 'Noto Sans CJK SC', 'Ubuntu', sans-serif; }\n"
    ".sv-sidebar { background-color: #111622; border-right: 1px solid #1E293B; padding: 14px 10px; }\n"
    ".sv-brand-title { font-size: 18px; font-weight: 700; color: #F8FAFC; }\n"
    ".sv-brand-sub { font-size: 11px; color: #94A3B8; }\n"
    ".sv-nav-btn { background: transparent; border: none; border-radius: 8px; padding: 9px 12px; color: #CBD5E1; }\n"
    ".sv-nav-btn:hover { background-color: #1C2333; }\n"
    ".sv-nav-btn:checked { background-color: #2563EB; color: #FFFFFF; font-weight: 600; }\n"
    ".sv-card { background-color: #161B28; border: 1px solid #253047; border-radius: 10px; padding: 14px; }\n"
    ".sv-card:hover { border-color: #3B82F6; background-color: #1A2132; }\n"
    ".sv-page-title { font-size: 20px; font-weight: 700; color: #F8FAFC; }\n"
    ".sv-muted { color: #94A3B8; font-size: 12px; }\n"
    ".sv-pill { background-color: #1E293B; color: #93C5FD; border-radius: 6px; padding: 2px 8px; font-size: 11px; }\n"
    ".sv-poster-frame { background-color: #0F172A; border: 1px solid #26344D; border-radius: 8px; padding: 2px; }\n"
    ".sv-poster-fallback { background-image: linear-gradient(155deg, #1E293B, #0F172A); border: 1px solid #334155; "
    "border-radius: 8px; }\n"
    ".sv-poster-monogram { font-size: 22px; font-weight: 700; color: #93C5FD; }\n"
    ".sv-poster-monogram-sm { font-size: 13px; font-weight: 700; color: #93C5FD; }\n"
    ".sv-poster-plat { font-size: 9px; font-weight: 700; color: #64748B; letter-spacing: 1px; }\n"
    ".sv-primary-btn { background-color: #2563EB; color: #FFFFFF; border-radius: 7px; padding: 6px 14px; border: none; "
    "font-weight: 600; }\n"
    ".sv-primary-btn:hover { background-color: #3B82F6; }\n"
    ".sv-sec-btn { background-color: #1E2638; color: #E2E8F0; border: 1px solid #334155; border-radius: 7px; padding: "
    "5px 12px; }\n"
    ".sv-sec-btn:hover { background-color: #27324A; }\n"
    "entry, spinbutton, combobox button { background-color: #111622; color: #F1F5F9; border: 1px solid #334155; "
    "border-radius: 6px; padding: 5px 8px; }\n"
    "textview, textview text { background-color: #0B0E14; color: #CBD5E1; font-family: monospace; font-size: 12px; }\n";

static void apply_css ( void )
{
    GtkCssProvider* prov = gtk_css_provider_new ();
    gtk_css_provider_load_from_data ( prov, DARK_MICA_CSS, -1, nullptr );
    GdkScreen* scr = gdk_screen_get_default ();
    if ( scr )
    {
        gtk_style_context_add_provider_for_screen (
            scr,
            GTK_STYLE_PROVIDER ( prov ),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
        );
    }
    g_object_unref ( prov );
}

static void set_status ( UiApp* app, const char* msg )
{
    if ( app && app->status_label && msg )
    {
        gtk_label_set_text ( GTK_LABEL ( app->status_label ), msg );
    }
}

static void clear_container ( GtkWidget* box )
{
    GList* children = gtk_container_get_children ( GTK_CONTAINER ( box ) );
    for ( GList* l = children; l != nullptr; l = l->next )
    {
        gtk_widget_destroy ( GTK_WIDGET ( l->data ) );
    }
    g_list_free ( children );
}

static void reload_backups ( UiApp* app );
static void populate_library ( UiApp* app );
static void populate_history_versions ( UiApp* app, const char* game_id );
static void populate_custom_list ( UiApp* app );
static void refresh_logs_view ( UiApp* app );
static void refresh_agent_status ( UiApp* app );

static void rescan_games ( UiApp* app )
{
    sv_detected_games_free ( app->games, app->game_count );
    app->games      = nullptr;
    app->game_count = 0;
    sv_game_entries_free ( app->custom_games, app->custom_count );
    app->custom_games = nullptr;
    app->custom_count = 0;

    sv_launcher_detect ( &app->launcher );
    sv_custom_games_load ( nullptr, &app->custom_games, &app->custom_count );
    sv_scan_games (
        &app->db,
        &app->launcher,
        &app->cfg,
        app->custom_games,
        app->custom_count,
        false,
        &app->games,
        &app->game_count
    );
    populate_library ( app );
    reload_backups ( app );

    char msg[ 128 ];
    snprintf ( msg, sizeof ( msg ), "Scanned %zu games (DB: %zu)", app->game_count, app->db.count );
    set_status ( app, msg );
}

static void on_backup_one_clicked ( GtkButton* btn, gpointer user_data )
{
    UiApp*      app = (UiApp*) user_data;
    const char* gid = (const char*) g_object_get_data ( G_OBJECT ( btn ), "game_id" );
    if ( !gid )
        return;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        if ( strcmp ( app->games[ i ].entry.id, gid ) == 0 )
        {
            char     ver[ 32 ] = "", err[ 256 ] = "", msg[ 320 ];
            bool     created = false;
            SvStatus st      = sv_backup_game_ex2 (
                &app->cfg,
                &app->games[ i ],
                ver,
                sizeof ( ver ),
                nullptr,
                nullptr,
                0,
                1,
                &created,
                false,
                err,
                sizeof ( err )
            );
            if ( st == SV_OK )
            {
                sv_strlcpy ( app->games[ i ].latest_backup_str, ver, sizeof ( app->games[ i ].latest_backup_str ) );
                if ( created && app->cfg.auto_sync_after_backup )
                {
                    int up = 0, dn = 0;
                    sv_cloud_sync_game ( &app->cfg, SV_CLOUD_NONE, app->cfg.sync_mode, gid, &up, &dn, nullptr, 0 );
                }
                snprintf (
                    msg,
                    sizeof ( msg ),
                    "%s: %s (%s)",
                    sv_game_display_name ( &app->games[ i ].entry ),
                    ver,
                    created ? "backed up" : "unchanged"
                );
                populate_library ( app );
                reload_backups ( app );
            }
            else
            {
                snprintf ( msg, sizeof ( msg ), "Backup failed: %s", err );
            }
            set_status ( app, msg );
            break;
        }
    }
}

static void on_export_one_clicked ( GtkButton* btn, gpointer user_data )
{
    UiApp*      app = (UiApp*) user_data;
    const char* gid = (const char*) g_object_get_data ( G_OBJECT ( btn ), "game_id" );
    if ( !gid )
        return;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        if ( strcmp ( app->games[ i ].entry.id, gid ) == 0 )
        {
            sv_ensure_dir ( app->cfg.export_dir );
            char ver[ 32 ], out_zip[ SV_MAX_PATH * 2 ], err[ 256 ] = "";
            sv_format_version_now ( ver, sizeof ( ver ) );
            snprintf ( out_zip, sizeof ( out_zip ), "%s/%s_%s.zip", app->cfg.export_dir, gid, ver );
            if ( sv_export_live_game_zip ( &app->cfg, &app->games[ i ], out_zip, err, sizeof ( err ) ) == SV_OK )
            {
                char msg[ SV_MAX_PATH * 2 + 64 ];
                snprintf ( msg, sizeof ( msg ), "Exported -> %s", out_zip );
                set_status ( app, msg );
            }
            else
            {
                set_status ( app, err );
            }
            break;
        }
    }
}

static void on_goto_restore_clicked ( GtkButton* btn, gpointer user_data )
{
    UiApp*      app = (UiApp*) user_data;
    const char* gid = (const char*) g_object_get_data ( G_OBJECT ( btn ), "game_id" );
    if ( gid )
        sv_strlcpy ( app->selected_hist_gid, gid, sizeof ( app->selected_hist_gid ) );
    reload_backups ( app );
    gtk_stack_set_visible_child_name ( GTK_STACK ( app->stack ), "history" );
}

static int             g_sort_cmp_ctx = 0;
static SvDetectedGame* g_sort_arr     = nullptr;
static int             cmp_idx_for_ui ( const void* a, const void* b )
{
    size_t ia = *(const size_t*) a;
    size_t ib = *(const size_t*) b;
    return sv_compare_detected_games ( &g_sort_arr[ ia ], &g_sort_arr[ ib ], (SvSortMode) g_sort_cmp_ctx );
}

static void make_title_monogram ( const char* title, char* out, size_t cap )
{
    if ( !out || cap == 0 )
        return;
    size_t w        = 0;
    bool   prev_sep = true;
    for ( const char* p = title ? title : ""; *p && w + 1 < cap && w < 2; ++p )
    {
        unsigned char c = (unsigned char) *p;
        if ( isalnum ( c ) )
        {
            if ( prev_sep )
                out[ w++ ] = (char) toupper ( c );
            prev_sep = false;
        }
        else
        {
            prev_sep = true;
        }
    }
    if ( w == 0 )
        out[ w++ ] = 'G';
    out[ w ] = '\0';
}

static GtkWidget* make_poster_widget ( const UiApp* app, const SvDetectedGame* g, bool list_row )
{
    int  width                   = list_row ? 36 : 92;
    int  height                  = list_row ? 54 : 138;
    char resolved[ SV_MAX_PATH ] = "";
    if ( g->entry.poster_path[ 0 ] )
    {
        sv_strlcpy ( resolved, g->entry.poster_path, sizeof ( resolved ) );
    }
    else
    {
        sv_poster_find_local ( &g->entry, &app->launcher, &app->cfg, resolved, sizeof ( resolved ) );
    }

    if ( resolved[ 0 ] )
    {
        GdkPixbuf* poster = gdk_pixbuf_new_from_file_at_scale ( resolved, width, height, TRUE, nullptr );
        if ( poster )
        {
            GtkWidget* frame = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 0 );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( frame ), "sv-poster-frame" );
            gtk_widget_set_size_request ( frame, width, height );
            gtk_widget_set_valign ( frame, GTK_ALIGN_CENTER );
            GtkWidget* img = gtk_image_new_from_pixbuf ( poster );
            gtk_box_pack_start ( GTK_BOX ( frame ), img, TRUE, TRUE, 0 );
            g_object_unref ( poster );
            return frame;
        }
    }

    // Graceful fallback badge when no local poster is cached or image cannot be decoded
    GtkWidget* badge = gtk_box_new ( GTK_ORIENTATION_VERTICAL, list_row ? 0 : 4 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( badge ), "sv-poster-fallback" );
    gtk_widget_set_size_request ( badge, width, height );
    gtk_widget_set_valign ( badge, GTK_ALIGN_CENTER );

    char mono[ 4 ] = "G";
    make_title_monogram ( sv_game_display_name ( &g->entry ), mono, sizeof ( mono ) );
    GtkWidget* m_lbl = gtk_label_new ( mono );
    gtk_style_context_add_class (
        gtk_widget_get_style_context ( m_lbl ),
        list_row ? "sv-poster-monogram-sm" : "sv-poster-monogram"
    );
    gtk_widget_set_valign ( m_lbl, GTK_ALIGN_END );
    gtk_box_pack_start ( GTK_BOX ( badge ), m_lbl, TRUE, TRUE, 0 );

    if ( !list_row )
    {
        char plat_up[ 32 ] = "GAME";
        sv_strlcpy ( plat_up, g->entry.platform[ 0 ] ? g->entry.platform : "GAME", sizeof ( plat_up ) );
        for ( char* p = plat_up; *p; ++p )
            *p = (char) toupper ( (unsigned char) *p );
        GtkWidget* p_lbl = gtk_label_new ( plat_up );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( p_lbl ), "sv-poster-plat" );
        gtk_label_set_ellipsize ( GTK_LABEL ( p_lbl ), PANGO_ELLIPSIZE_END );
        gtk_widget_set_valign ( p_lbl, GTK_ALIGN_START );
        gtk_box_pack_start ( GTK_BOX ( badge ), p_lbl, TRUE, TRUE, 0 );
    }
    else
    {
        gtk_widget_set_valign ( m_lbl, GTK_ALIGN_CENTER );
    }
    return badge;
}

static GtkWidget* make_game_card ( UiApp* app, const SvDetectedGame* g, bool list_row )
{
    GtkWidget* card = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, list_row ? 10 : 12 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( card ), "sv-card" );
    if ( !list_row )
        gtk_widget_set_size_request ( card, 340, 152 );

    GtkWidget* poster_w = make_poster_widget ( app, g, list_row );
    gtk_box_pack_start ( GTK_BOX ( card ), poster_w, FALSE, FALSE, 0 );

    GtkWidget* header = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* title  = gtk_label_new ( sv_game_display_name ( &g->entry ) );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_label_set_ellipsize ( GTK_LABEL ( title ), PANGO_ELLIPSIZE_END );
    gtk_widget_set_hexpand ( title, TRUE );

    GtkWidget* plat = gtk_label_new ( g->entry.platform );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( plat ), "sv-pill" );
    gtk_box_pack_start ( GTK_BOX ( header ), title, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( header ), plat, FALSE, FALSE, 0 );

    char sz[ 32 ], bk[ 32 ], info[ 192 ];
    sv_format_size ( g->save_size, sz, sizeof ( sz ) );
    if ( g->latest_backup_str[ 0 ] )
        sv_format_version_display ( g->latest_backup_str, bk, sizeof ( bk ) );
    else
        sv_strlcpy ( bk, sv_tr ( STR_LIB_NONE ), sizeof ( bk ) );
    snprintf (
        info,
        sizeof ( info ),
        "%s: %s · %s: %s",
        sv_tr ( STR_LIB_SAVE_LBL ),
        sz,
        sv_tr ( STR_LIB_LATEST_BACKUP_LBL ),
        bk
    );
    GtkWidget* sub = gtk_label_new ( info );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( sub ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( sub ), 0.0f );
    gtk_label_set_ellipsize ( GTK_LABEL ( sub ), PANGO_ELLIPSIZE_END );

    GtkWidget* btns = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 6 );
    GtkWidget* b_bk = gtk_button_new_with_label ( sv_tr ( STR_LIB_BACKUP_NOW ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_bk ), "sv-primary-btn" );
    g_object_set_data_full ( G_OBJECT ( b_bk ), "game_id", g_strdup ( g->entry.id ), g_free );
    g_signal_connect ( b_bk, "clicked", G_CALLBACK ( on_backup_one_clicked ), app );

    GtkWidget* b_exp = gtk_button_new_with_label ( sv_tr ( STR_LIB_EXPORT ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_exp ), "sv-sec-btn" );
    g_object_set_data_full ( G_OBJECT ( b_exp ), "game_id", g_strdup ( g->entry.id ), g_free );
    g_signal_connect ( b_exp, "clicked", G_CALLBACK ( on_export_one_clicked ), app );

    GtkWidget* b_rst = gtk_button_new_with_label ( sv_tr ( STR_LIB_RESTORE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_rst ), "sv-sec-btn" );
    g_object_set_data_full ( G_OBJECT ( b_rst ), "game_id", g_strdup ( g->entry.id ), g_free );
    g_signal_connect ( b_rst, "clicked", G_CALLBACK ( on_goto_restore_clicked ), app );

    gtk_box_pack_start ( GTK_BOX ( btns ), b_bk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( btns ), b_exp, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( btns ), b_rst, FALSE, FALSE, 0 );

    GtkWidget* col = gtk_box_new ( GTK_ORIENTATION_VERTICAL, list_row ? 4 : 6 );
    gtk_box_pack_start ( GTK_BOX ( col ), header, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( col ), sub, FALSE, FALSE, 0 );
    if ( list_row )
    {
        gtk_box_pack_start ( GTK_BOX ( card ), col, TRUE, TRUE, 0 );
        gtk_box_pack_end ( GTK_BOX ( card ), btns, FALSE, FALSE, 0 );
    }
    else
    {
        gtk_box_pack_end ( GTK_BOX ( col ), btns, FALSE, FALSE, 0 );
        gtk_box_pack_start ( GTK_BOX ( card ), col, TRUE, TRUE, 0 );
    }
    return card;
}

static void populate_library ( UiApp* app )
{
    clear_container ( app->lib_flow );
    clear_container ( app->lib_list );

    const char* q         = gtk_entry_get_text ( GTK_ENTRY ( app->lib_search ) );
    bool        inst_only = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->lib_installed_chk ) );
    gchar*      plat_sel  = gtk_combo_box_text_get_active_text ( GTK_COMBO_BOX_TEXT ( app->lib_plat ) );

    size_t* indices = (size_t*) malloc ( ( app->game_count ? app->game_count : 1 ) * sizeof ( size_t ) );
    size_t  shown   = 0;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        const SvDetectedGame* g = &app->games[ i ];
        if ( inst_only && !g->entry.is_installed )
            continue;
        if ( plat_sel && strcmp ( plat_sel, sv_tr ( STR_LIB_ALL_PLATFORMS ) ) != 0
             && sv_strcasecmp ( g->entry.platform, plat_sel ) != 0 )
            continue;
        if ( q && q[ 0 ] && !sv_strcasestr ( g->entry.title, q ) && !sv_strcasestr ( g->entry.zh_cn, q )
             && !sv_strcasestr ( g->entry.id, q ) )
            continue;
        indices[ shown++ ] = i;
    }
    g_free ( plat_sel );

    if ( shown > 1 )
    {
        g_sort_cmp_ctx = gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->lib_sort ) );
        if ( g_sort_cmp_ctx < 0 )
            g_sort_cmp_ctx = 0;
        g_sort_arr = app->games;
        qsort ( indices, shown, sizeof ( size_t ), cmp_idx_for_ui );
    }

    bool is_list = ( app->cfg.view_mode == SV_VIEW_LIST );
    for ( size_t k = 0; k < shown; ++k )
    {
        const SvDetectedGame* g = &app->games[ indices[ k ] ];
        if ( is_list )
        {
            gtk_list_box_insert ( GTK_LIST_BOX ( app->lib_list ), make_game_card ( app, g, true ), -1 );
        }
        else
        {
            gtk_flow_box_insert ( GTK_FLOW_BOX ( app->lib_flow ), make_game_card ( app, g, false ), -1 );
        }
    }
    free ( indices );

    gtk_stack_set_visible_child_name ( GTK_STACK ( app->lib_content_stack ), is_list ? "list" : "grid" );
    gtk_widget_show_all ( app->lib_content_stack );
}

static void on_lib_filter_changed ( GtkWidget* w, gpointer user_data )
{
    (void) w;
    populate_library ( (UiApp*) user_data );
}

static void on_lib_toggle_view ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app         = (UiApp*) user_data;
    app->cfg.view_mode = ( app->cfg.view_mode == SV_VIEW_GRID ) ? SV_VIEW_LIST : SV_VIEW_GRID;
    gtk_button_set_label (
        GTK_BUTTON ( app->lib_view_btn ),
        app->cfg.view_mode == SV_VIEW_GRID ? sv_tr ( STR_LIB_VIEW_LIST ) : sv_tr ( STR_LIB_VIEW_GRID )
    );
    sv_config_save ( &app->cfg, nullptr );
    populate_library ( app );
}

static void on_lib_rescan ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    rescan_games ( (UiApp*) user_data );
}

static UiApp* g_active_ui = nullptr;

typedef struct PosterIdleUpdate
{
    char steam_id[ 32 ];
    char poster_path[ SV_MAX_PATH ];
} PosterIdleUpdate;

static gboolean poster_idle_apply ( gpointer data )
{
    PosterIdleUpdate* u   = (PosterIdleUpdate*) data;
    UiApp*            app = g_active_ui;
    if ( app )
    {
        bool updated = false;
        for ( size_t i = 0; i < app->game_count; ++i )
        {
            if ( strcmp ( app->games[ i ].entry.steam_id, u->steam_id ) == 0 )
            {
                sv_strlcpy (
                    app->games[ i ].entry.poster_path,
                    u->poster_path,
                    sizeof ( app->games[ i ].entry.poster_path )
                );
                updated = true;
            }
        }
        if ( updated )
            populate_library ( app );
    }
    free ( u );
    return G_SOURCE_REMOVE;
}

static void on_poster_fetched_cb ( void* ctx, const char* steam_id, const char* poster_path, bool ok )
{
    (void) ctx;
    if ( !ok || !steam_id || !poster_path || !poster_path[ 0 ] )
        return;
    PosterIdleUpdate* u = (PosterIdleUpdate*) calloc ( 1, sizeof ( PosterIdleUpdate ) );
    if ( !u )
        return;
    sv_strlcpy ( u->steam_id, steam_id, sizeof ( u->steam_id ) );
    sv_strlcpy ( u->poster_path, poster_path, sizeof ( u->poster_path ) );
    g_idle_add ( poster_idle_apply, u );
}

static void on_lib_fetch_posters ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app    = (UiApp*) user_data;
    int    queued = 0;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        const SvGameEntry* e = &app->games[ i ].entry;
        if ( !e->poster_path[ 0 ] && e->steam_id[ 0 ] )
        {
            if ( sv_poster_fetch_steam_async ( e->steam_id, on_poster_fetched_cb, nullptr ) )
            {
                ++queued;
            }
        }
    }
    char msg[ 128 ];
    snprintf (
        msg,
        sizeof ( msg ),
        queued > 0 ? "Fetching %d missing Steam posters..." : "All Steam posters cached.",
        queued
    );
    set_status ( app, msg );
}

static void on_lib_backup_all ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app         = (UiApp*) user_data;
    int    created_cnt = 0, ok_cnt = 0;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        bool created   = false;
        char ver[ 32 ] = "";
        if ( sv_backup_game_ex2 (
                 &app->cfg,
                 &app->games[ i ],
                 ver,
                 sizeof ( ver ),
                 nullptr,
                 nullptr,
                 (int) i,
                 (int) app->game_count,
                 &created,
                 true,
                 nullptr,
                 0
             )
             == SV_OK )
        {
            ++ok_cnt;
            if ( created )
                ++created_cnt;
        }
    }
    if ( created_cnt > 0 && app->cfg.auto_sync_after_backup )
    {
        int up = 0, dn = 0;
        sv_cloud_sync_all ( &app->cfg, SV_CLOUD_NONE, app->cfg.sync_mode, &up, &dn, nullptr, 0 );
    }
    populate_library ( app );
    reload_backups ( app );
    char msg[ 128 ];
    snprintf ( msg, sizeof ( msg ), "Backup All: %d checked, %d new versions created", ok_cnt, created_cnt );
    set_status ( app, msg );
}

static void on_open_backup_dir ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app = (UiApp*) user_data;
    sv_ensure_dir ( app->cfg.backup_dir );
    const char* argv[] = { "xdg-open", app->cfg.backup_dir, nullptr };
    if ( fork () == 0 )
    {
        execvp ( "xdg-open", (char* const*) argv );
        _exit ( 127 );
    }
}

static void on_hist_pin ( GtkButton* btn, gpointer user_data )
{
    UiApp* app = (UiApp*) user_data;
    size_t gi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "gi" ) );
    size_t vi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "vi" ) );
    if ( gi < app->group_count && vi < app->groups[ gi ].version_count )
    {
        SvBackupVersion* v = &app->groups[ gi ].versions[ vi ];
        sv_set_backup_pin ( v, !v->is_permanent );
        populate_history_versions ( app, app->groups[ gi ].game_id );
    }
}

static void on_hist_verify ( GtkButton* btn, gpointer user_data )
{
    UiApp* app = (UiApp*) user_data;
    size_t gi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "gi" ) );
    size_t vi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "vi" ) );
    if ( gi < app->group_count && vi < app->groups[ gi ].version_count )
    {
        char err[ 256 ] = "", msg[ 300 ];
        bool ok         = sv_verify_backup_version ( &app->groups[ gi ].versions[ vi ], err, sizeof ( err ) );
        snprintf (
            msg,
            sizeof ( msg ),
            ok ? "Verify OK: %s" : "Verify FAILED: %s",
            ok ? app->groups[ gi ].versions[ vi ].version_id : err
        );
        set_status ( app, msg );
    }
}

static void on_hist_restore ( GtkButton* btn, gpointer user_data )
{
    UiApp* app = (UiApp*) user_data;
    size_t gi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "gi" ) );
    size_t vi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "vi" ) );
    if ( gi < app->group_count && vi < app->groups[ gi ].version_count )
    {
        bool     conflict   = false;
        char     err[ 256 ] = "", msg[ 320 ];
        SvStatus st         = sv_restore_game (
            &app->cfg,
            &app->launcher,
            &app->groups[ gi ].versions[ vi ],
            false,
            &conflict,
            err,
            sizeof ( err )
        );
        if ( st == SV_ERR_CONFLICT && conflict )
        {
            GtkWidget* dlg = gtk_message_dialog_new (
                GTK_WINDOW ( app->window ),
                GTK_DIALOG_MODAL,
                GTK_MESSAGE_QUESTION,
                GTK_BUTTONS_YES_NO,
                "Local save files are newer than this backup. Overwrite?"
            );
            int resp = gtk_dialog_run ( GTK_DIALOG ( dlg ) );
            gtk_widget_destroy ( dlg );
            if ( resp == GTK_RESPONSE_YES )
            {
                st = sv_restore_game (
                    &app->cfg,
                    &app->launcher,
                    &app->groups[ gi ].versions[ vi ],
                    true,
                    nullptr,
                    err,
                    sizeof ( err )
                );
            }
        }
        snprintf (
            msg,
            sizeof ( msg ),
            st == SV_OK ? "Restored %s (%s)" : "Restore failed: %s",
            st == SV_OK ? app->groups[ gi ].game_title : err,
            app->groups[ gi ].versions[ vi ].version_id
        );
        set_status ( app, msg );
    }
}

static void on_hist_delete ( GtkButton* btn, gpointer user_data )
{
    UiApp* app = (UiApp*) user_data;
    size_t gi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "gi" ) );
    size_t vi  = GPOINTER_TO_SIZE ( g_object_get_data ( G_OBJECT ( btn ), "vi" ) );
    if ( gi < app->group_count && vi < app->groups[ gi ].version_count )
    {
        char gid[ SV_MAX_ID ];
        sv_strlcpy ( gid, app->groups[ gi ].game_id, sizeof ( gid ) );
        sv_delete_backup_version ( &app->groups[ gi ].versions[ vi ] );
        reload_backups ( app );
        populate_history_versions ( app, gid );
        set_status ( app, "Deleted backup version" );
    }
}

static void populate_history_versions ( UiApp* app, const char* game_id )
{
    clear_container ( app->hist_vers_list );
    if ( !game_id || !game_id[ 0 ] )
        return;
    sv_strlcpy ( app->selected_hist_gid, game_id, sizeof ( app->selected_hist_gid ) );

    for ( size_t gi = 0; gi < app->group_count; ++gi )
    {
        if ( strcmp ( app->groups[ gi ].game_id, game_id ) != 0 )
            continue;
        for ( size_t vi = 0; vi < app->groups[ gi ].version_count; ++vi )
        {
            const SvBackupVersion* v   = &app->groups[ gi ].versions[ vi ];
            GtkWidget*             row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 10 );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( row ), "sv-card" );

            char disp[ 32 ], sz[ 32 ], text[ 512 ];
            sv_format_version_display ( v->version_id, disp, sizeof ( disp ) );
            sv_format_size ( v->size_bytes, sz, sizeof ( sz ) );
            snprintf (
                text,
                sizeof ( text ),
                "%s  (%s)%s%s",
                disp,
                sz,
                v->is_permanent ? "  [PINNED]" : "",
                v->note[ 0 ] ? v->note : ""
            );

            GtkWidget* lbl = gtk_label_new ( text );
            gtk_label_set_xalign ( GTK_LABEL ( lbl ), 0.0f );
            gtk_widget_set_hexpand ( lbl, TRUE );
            gtk_box_pack_start ( GTK_BOX ( row ), lbl, TRUE, TRUE, 0 );

            GtkWidget* b_pin =
                gtk_button_new_with_label ( v->is_permanent ? sv_tr ( STR_HIST_UNPIN ) : sv_tr ( STR_HIST_PIN ) );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( b_pin ), "sv-sec-btn" );
            g_object_set_data ( G_OBJECT ( b_pin ), "gi", GSIZE_TO_POINTER ( gi ) );
            g_object_set_data ( G_OBJECT ( b_pin ), "vi", GSIZE_TO_POINTER ( vi ) );
            g_signal_connect ( b_pin, "clicked", G_CALLBACK ( on_hist_pin ), app );

            GtkWidget* b_ver = gtk_button_new_with_label ( "Verify" );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( b_ver ), "sv-sec-btn" );
            g_object_set_data ( G_OBJECT ( b_ver ), "gi", GSIZE_TO_POINTER ( gi ) );
            g_object_set_data ( G_OBJECT ( b_ver ), "vi", GSIZE_TO_POINTER ( vi ) );
            g_signal_connect ( b_ver, "clicked", G_CALLBACK ( on_hist_verify ), app );

            GtkWidget* b_rst = gtk_button_new_with_label ( sv_tr ( STR_HIST_RESTORE_BTN ) );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( b_rst ), "sv-primary-btn" );
            g_object_set_data ( G_OBJECT ( b_rst ), "gi", GSIZE_TO_POINTER ( gi ) );
            g_object_set_data ( G_OBJECT ( b_rst ), "vi", GSIZE_TO_POINTER ( vi ) );
            g_signal_connect ( b_rst, "clicked", G_CALLBACK ( on_hist_restore ), app );

            GtkWidget* b_del = gtk_button_new_with_label ( sv_tr ( STR_HIST_DELETE ) );
            gtk_style_context_add_class ( gtk_widget_get_style_context ( b_del ), "sv-sec-btn" );
            g_object_set_data ( G_OBJECT ( b_del ), "gi", GSIZE_TO_POINTER ( gi ) );
            g_object_set_data ( G_OBJECT ( b_del ), "vi", GSIZE_TO_POINTER ( vi ) );
            g_signal_connect ( b_del, "clicked", G_CALLBACK ( on_hist_delete ), app );

            gtk_box_pack_end ( GTK_BOX ( row ), b_del, FALSE, FALSE, 0 );
            gtk_box_pack_end ( GTK_BOX ( row ), b_rst, FALSE, FALSE, 0 );
            gtk_box_pack_end ( GTK_BOX ( row ), b_ver, FALSE, FALSE, 0 );
            gtk_box_pack_end ( GTK_BOX ( row ), b_pin, FALSE, FALSE, 0 );
            gtk_list_box_insert ( GTK_LIST_BOX ( app->hist_vers_list ), row, -1 );
        }
        break;
    }
    gtk_widget_show_all ( app->hist_vers_list );
}

static void on_hist_game_selected ( GtkListBox* box, GtkListBoxRow* row, gpointer user_data )
{
    (void) box;
    if ( !row )
        return;
    UiApp*      app = (UiApp*) user_data;
    const char* gid = (const char*) g_object_get_data ( G_OBJECT ( row ), "game_id" );
    if ( gid )
        populate_history_versions ( app, gid );
}

static void reload_backups ( UiApp* app )
{
    sv_backup_groups_free ( app->groups, app->group_count );
    app->groups      = nullptr;
    app->group_count = 0;
    sv_list_backups ( &app->cfg, &app->groups, &app->group_count );

    clear_container ( app->hist_games_list );
    for ( size_t i = 0; i < app->group_count; ++i )
    {
        char sz[ 32 ], label_txt[ 320 ];
        sv_format_size ( app->groups[ i ].total_size, sz, sizeof ( sz ) );
        snprintf (
            label_txt,
            sizeof ( label_txt ),
            "%s (%zu · %s)",
            app->groups[ i ].game_title,
            app->groups[ i ].version_count,
            sz
        );
        GtkWidget* lbl = gtk_label_new ( label_txt );
        gtk_label_set_xalign ( GTK_LABEL ( lbl ), 0.0f );
        gtk_widget_set_margin_top ( lbl, 6 );
        gtk_widget_set_margin_bottom ( lbl, 6 );
        gtk_widget_set_margin_start ( lbl, 8 );
        GtkWidget* row = gtk_list_box_row_new ();
        gtk_container_add ( GTK_CONTAINER ( row ), lbl );
        g_object_set_data_full ( G_OBJECT ( row ), "game_id", g_strdup ( app->groups[ i ].game_id ), g_free );
        gtk_list_box_insert ( GTK_LIST_BOX ( app->hist_games_list ), row, -1 );
    }
    gtk_widget_show_all ( app->hist_games_list );
    if ( app->selected_hist_gid[ 0 ] )
    {
        populate_history_versions ( app, app->selected_hist_gid );
    }
    else if ( app->group_count > 0 )
    {
        populate_history_versions ( app, app->groups[ 0 ].game_id );
    }
}

static void on_custom_save ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp*      app   = (UiApp*) user_data;
    const char* title = gtk_entry_get_text ( GTK_ENTRY ( app->cust_title_entry ) );
    const char* proc  = gtk_entry_get_text ( GTK_ENTRY ( app->cust_proc_entry ) );
    const char* path  = gtk_entry_get_text ( GTK_ENTRY ( app->cust_path_entry ) );
    if ( !title[ 0 ] || !path[ 0 ] )
    {
        set_status ( app, "Game title and save path are required." );
        return;
    }
    SvGameEntry* next =
        (SvGameEntry*) realloc ( app->custom_games, ( app->custom_count + 1 ) * sizeof ( SvGameEntry ) );
    if ( !next )
        return;
    app->custom_games = next;
    SvGameEntry* e    = &app->custom_games[ app->custom_count++ ];
    memset ( e, 0, sizeof ( *e ) );
    sv_strlist_init ( &e->win_templates );
    sv_strlist_init ( &e->reg_templates );
    sv_strlist_init ( &e->exe_names );
    snprintf ( e->id, sizeof ( e->id ), "custom_%llu", (unsigned long long) sv_now_unix_ms () );
    sv_strlcpy ( e->title, title, sizeof ( e->title ) );
    sv_strlcpy ( e->platform, "Custom", sizeof ( e->platform ) );
    e->is_custom    = true;
    e->auto_monitor = true;
    sv_strlist_push ( &e->win_templates, path );
    if ( proc[ 0 ] )
        sv_strlist_push ( &e->exe_names, proc );

    sv_custom_games_save ( nullptr, app->custom_games, app->custom_count );
    gtk_entry_set_text ( GTK_ENTRY ( app->cust_title_entry ), "" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cust_proc_entry ), "" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cust_path_entry ), "" );
    populate_custom_list ( app );
    rescan_games ( app );
}

static void on_custom_browse ( GtkButton* btn, gpointer user_data )
{
    UiApp*     app    = (UiApp*) user_data;
    bool       is_dir = GPOINTER_TO_INT ( g_object_get_data ( G_OBJECT ( btn ), "is_dir" ) ) != 0;
    GtkWidget* dlg    = gtk_file_chooser_dialog_new (
        is_dir ? "Select Save Folder" : "Select Save File",
        GTK_WINDOW ( app->window ),
        is_dir ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER : GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel",
        GTK_RESPONSE_CANCEL,
        "_Open",
        GTK_RESPONSE_ACCEPT,
        nullptr
    );
    if ( gtk_dialog_run ( GTK_DIALOG ( dlg ) ) == GTK_RESPONSE_ACCEPT )
    {
        char* fn = gtk_file_chooser_get_filename ( GTK_FILE_CHOOSER ( dlg ) );
        if ( fn )
        {
            gtk_entry_set_text ( GTK_ENTRY ( app->cust_path_entry ), fn );
            g_free ( fn );
        }
    }
    gtk_widget_destroy ( dlg );
}

static void on_export_archive_btn ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app = (UiApp*) user_data;
    sv_ensure_dir ( app->cfg.export_dir );
    char ver[ 32 ], out_zip[ SV_MAX_PATH * 2 ], err[ 256 ] = "";
    sv_format_version_now ( ver, sizeof ( ver ) );
    snprintf ( out_zip, sizeof ( out_zip ), "%s/GameSaver_Archive_%s.zip", app->cfg.export_dir, ver );
    if ( sv_export_archive ( &app->cfg, nullptr, 0, 0, true, false, out_zip, err, sizeof ( err ) ) == SV_OK )
    {
        char msg[ SV_MAX_PATH * 2 + 64 ];
        snprintf ( msg, sizeof ( msg ), "Exported full archive -> %s", out_zip );
        set_status ( app, msg );
    }
    else
    {
        set_status ( app, err );
    }
}

static void on_import_archive_btn ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp*     app = (UiApp*) user_data;
    GtkWidget* dlg = gtk_file_chooser_dialog_new (
        "Import Archive (.zip / .svb)",
        GTK_WINDOW ( app->window ),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel",
        GTK_RESPONSE_CANCEL,
        "_Import",
        GTK_RESPONSE_ACCEPT,
        nullptr
    );
    if ( gtk_dialog_run ( GTK_DIALOG ( dlg ) ) == GTK_RESPONSE_ACCEPT )
    {
        char* fn = gtk_file_chooser_get_filename ( GTK_FILE_CHOOSER ( dlg ) );
        if ( fn )
        {
            int  cnt        = 0;
            char err[ 256 ] = "", msg[ 128 ];
            if ( sv_import_archive ( &app->cfg, fn, false, &cnt, err, sizeof ( err ) ) == SV_OK )
            {
                snprintf ( msg, sizeof ( msg ), "Imported %d backup versions", cnt );
                set_status ( app, msg );
                rescan_games ( app );
            }
            else
            {
                set_status ( app, err );
            }
            g_free ( fn );
        }
    }
    gtk_widget_destroy ( dlg );
}

static void populate_custom_list ( UiApp* app )
{
    clear_container ( app->cust_list_box );
    for ( size_t i = 0; i < app->custom_count; ++i )
    {
        char txt[ 512 ];
        snprintf (
            txt,
            sizeof ( txt ),
            "%s  —  %s",
            app->custom_games[ i ].title,
            app->custom_games[ i ].win_templates.count > 0 ? app->custom_games[ i ].win_templates.items[ 0 ] : ""
        );
        GtkWidget* lbl = gtk_label_new ( txt );
        gtk_label_set_xalign ( GTK_LABEL ( lbl ), 0.0f );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( lbl ), "sv-card" );
        gtk_list_box_insert ( GTK_LIST_BOX ( app->cust_list_box ), lbl, -1 );
    }
    gtk_widget_show_all ( app->cust_list_box );
}

static void on_cloud_save_and_sync ( GtkButton* btn, gpointer user_data )
{
    UiApp* app              = (UiApp*) user_data;
    bool   do_sync          = GPOINTER_TO_INT ( g_object_get_data ( G_OBJECT ( btn ), "do_sync" ) ) != 0;
    app->cfg.sync_mode      = gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->cloud_mode_combo ) ) == 1
                                ? SV_SYNC_BIDIRECTIONAL
                                : SV_SYNC_INCREMENTAL;
    app->cfg.gdrive.enabled = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->cloud_gd_chk ) );
    sv_strlcpy (
        app->cfg.gdrive.local_sync_dir,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_gd_dir ) ),
        sizeof ( app->cfg.gdrive.local_sync_dir )
    );
    app->cfg.gdrive.use_local_sync = true;

    app->cfg.onedrive.enabled = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->cloud_od_chk ) );
    sv_strlcpy (
        app->cfg.onedrive.local_sync_dir,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_od_dir ) ),
        sizeof ( app->cfg.onedrive.local_sync_dir )
    );
    app->cfg.onedrive.use_local_sync = true;

    app->cfg.webdav.enabled = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->cloud_wd_chk ) );
    sv_strlcpy (
        app->cfg.webdav.url,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_url ) ),
        sizeof ( app->cfg.webdav.url )
    );
    sv_strlcpy (
        app->cfg.webdav.username,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_user ) ),
        sizeof ( app->cfg.webdav.username )
    );
    sv_strlcpy (
        app->cfg.webdav.password,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_pass ) ),
        sizeof ( app->cfg.webdav.password )
    );
    app->cfg.redundant_cloud_backup = true;
    sv_config_save ( &app->cfg, nullptr );

    if ( do_sync )
    {
        int      up = 0, dn = 0;
        char     err[ 256 ] = "", msg[ 320 ];
        SvStatus st = sv_cloud_sync_all ( &app->cfg, SV_CLOUD_NONE, app->cfg.sync_mode, &up, &dn, err, sizeof ( err ) );
        if ( st == SV_OK )
            snprintf ( msg, sizeof ( msg ), "Cloud sync complete: %d uploaded, %d downloaded", up, dn );
        else
            snprintf ( msg, sizeof ( msg ), "Cloud sync error: %s", err );
        gtk_label_set_text ( GTK_LABEL ( app->cloud_status_lbl ), msg );
        set_status ( app, msg );
    }
    else
    {
        set_status ( app, "Cloud settings saved." );
    }
}

static void on_cloud_test_webdav ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp*         app = (UiApp*) user_data;
    SvWebDavConfig wd  = app->cfg.webdav;
    sv_strlcpy ( wd.url, gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_url ) ), sizeof ( wd.url ) );
    sv_strlcpy ( wd.username, gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_user ) ), sizeof ( wd.username ) );
    sv_strlcpy ( wd.password, gtk_entry_get_text ( GTK_ENTRY ( app->cloud_wd_pass ) ), sizeof ( wd.password ) );
    char msg[ 256 ] = "";
    sv_webdav_test ( &wd, msg, sizeof ( msg ) );
    gtk_label_set_text ( GTK_LABEL ( app->cloud_status_lbl ), msg );
    set_status ( app, msg );
}

static void refresh_logs_view ( UiApp* app )
{
    char*          tail = sv_log_read_tail ( 65536 );
    GtkTextBuffer* buf  = gtk_text_view_get_buffer ( GTK_TEXT_VIEW ( app->log_text_view ) );
    if ( !tail || !tail[ 0 ] )
    {
        gtk_text_buffer_set_text ( buf, sv_tr ( STR_LOG_EMPTY ), -1 );
        free ( tail );
        return;
    }
    int f = gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->log_filter_combo ) );
    if ( f <= 0 )
    {
        gtk_text_buffer_set_text ( buf, tail, -1 );
    }
    else
    {
        const char* needle  = ( f == 1 ) ? "[INFO]" : ( ( f == 2 ) ? "[WARN]" : "[ERROR]" );
        GString*    gs      = g_string_new ( "" );
        char*       saveptr = nullptr;
        for ( char* line = strtok_r ( tail, "\n", &saveptr ); line; line = strtok_r ( nullptr, "\n", &saveptr ) )
        {
            if ( strstr ( line, needle ) )
            {
                g_string_append ( gs, line );
                g_string_append_c ( gs, '\n' );
            }
        }
        gtk_text_buffer_set_text ( buf, gs->str, -1 );
        g_string_free ( gs, TRUE );
    }
    free ( tail );
}

static void on_logs_refresh ( GtkWidget* w, gpointer user_data )
{
    (void) w;
    refresh_logs_view ( (UiApp*) user_data );
}

static void on_logs_clear ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    sv_log_clear ();
    refresh_logs_view ( (UiApp*) user_data );
}

static void refresh_agent_status ( UiApp* app )
{
    SvAgentStatus st = { 0 };
    bool          ok = sv_agent_query_status ( &st );
    char          txt[ 256 ];
    if ( ok && st.connected )
    {
        snprintf (
            txt,
            sizeof ( txt ),
            "%s (PID %u, %d %s, %llu KB)",
            st.paused ? sv_tr ( STR_AGENT_PAUSED ) : sv_tr ( STR_AGENT_RUNNING ),
            st.pid,
            st.watched_games,
            sv_tr ( STR_UNIT_GAMES ),
            (unsigned long long) st.working_set_kb
        );
    }
    else
    {
        sv_strlcpy ( txt, sv_tr ( STR_AGENT_STOPPED ), sizeof ( txt ) );
    }
    if ( app->agent_badge )
        gtk_label_set_text ( GTK_LABEL ( app->agent_badge ), txt );
    if ( app->set_agent_lbl )
        gtk_label_set_text ( GTK_LABEL ( app->set_agent_lbl ), txt );
}

static void on_agent_cmd ( GtkButton* btn, gpointer user_data )
{
    UiApp*      app = (UiApp*) user_data;
    const char* cmd = (const char*) g_object_get_data ( G_OBJECT ( btn ), "cmd" );
    if ( !cmd )
        return;
    if ( strcmp ( cmd, "START" ) == 0 )
    {
        sv_agent_launch_if_needed ();
    }
    else
    {
        sv_agent_send_cmd ( cmd, nullptr, 0 );
    }
    refresh_agent_status ( app );
}

static void on_settings_save ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp* app      = (UiApp*) user_data;
    int    lang_idx = gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->set_lang_combo ) );
    sv_strlcpy ( app->cfg.language, ( lang_idx == 1 ) ? "en_US" : "zh_CN", sizeof ( app->cfg.language ) );
    sv_i18n_set_lang ( sv_i18n_from_code ( app->cfg.language ) );
    sv_strlcpy (
        app->cfg.backup_dir,
        gtk_entry_get_text ( GTK_ENTRY ( app->set_backup_dir ) ),
        sizeof ( app->cfg.backup_dir )
    );
    app->cfg.max_backups            = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_max_spin ) );
    app->cfg.auto_sync_after_backup = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->set_autosync_chk ) );
    app->cfg.backup_all_accounts    = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->set_allacct_chk ) );
    sv_config_save ( &app->cfg, nullptr );
    sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    set_status ( app, "Settings saved." );
}

static void on_nav_toggled ( GtkToggleButton* btn, gpointer user_data )
{
    if ( !gtk_toggle_button_get_active ( btn ) )
        return;
    UiApp*      app  = (UiApp*) user_data;
    const char* page = (const char*) g_object_get_data ( G_OBJECT ( btn ), "page" );
    if ( !page )
        return;
    gtk_stack_set_visible_child_name ( GTK_STACK ( app->stack ), page );
    if ( strcmp ( page, "history" ) == 0 )
        reload_backups ( app );
    else if ( strcmp ( page, "logs" ) == 0 )
        refresh_logs_view ( app );
    else if ( strcmp ( page, "settings" ) == 0 )
        refresh_agent_status ( app );
}

static GtkWidget* build_library_page ( UiApp* app )
{
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* top   = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* title = gtk_label_new ( sv_tr ( STR_LIB_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_box_pack_start ( GTK_BOX ( top ), title, FALSE, FALSE, 0 );

    GtkWidget* b_rescan = gtk_button_new_with_label ( sv_tr ( STR_LIB_RESCAN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_rescan ), "sv-sec-btn" );
    g_signal_connect ( b_rescan, "clicked", G_CALLBACK ( on_lib_rescan ), app );

    GtkWidget* b_posters = gtk_button_new_with_label ( "Posters" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_posters ), "sv-sec-btn" );
    g_signal_connect ( b_posters, "clicked", G_CALLBACK ( on_lib_fetch_posters ), app );

    GtkWidget* b_open = gtk_button_new_with_label ( sv_tr ( STR_LIB_OPEN_BACKUP_DIR ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_open ), "sv-sec-btn" );
    g_signal_connect ( b_open, "clicked", G_CALLBACK ( on_open_backup_dir ), app );

    GtkWidget* b_all = gtk_button_new_with_label ( sv_tr ( STR_LIB_BACKUP_ALL ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_all ), "sv-primary-btn" );
    g_signal_connect ( b_all, "clicked", G_CALLBACK ( on_lib_backup_all ), app );

    gtk_box_pack_end ( GTK_BOX ( top ), b_all, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), b_open, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), b_posters, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), b_rescan, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), top, FALSE, FALSE, 0 );

    GtkWidget* bar  = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    app->lib_search = gtk_search_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->lib_search ), sv_tr ( STR_LIB_SEARCH_HINT ) );
    gtk_widget_set_hexpand ( app->lib_search, TRUE );
    g_signal_connect ( app->lib_search, "search-changed", G_CALLBACK ( on_lib_filter_changed ), app );

    app->lib_sort = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), "Name A-Z" );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), "Name Z-A" );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), "Save Updated" );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), "Latest Backup" );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->lib_sort ), 0 );
    g_signal_connect ( app->lib_sort, "changed", G_CALLBACK ( on_lib_filter_changed ), app );

    app->lib_plat = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_plat ), sv_tr ( STR_LIB_ALL_PLATFORMS ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_plat ), "Steam" );
    const char* platforms[] = { "Heroic", "Lutris", "Bottles", "Wine", "Linux" };
    for ( size_t i = 0; i < G_N_ELEMENTS ( platforms ); ++i )
        gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_plat ), platforms[ i ] );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_plat ), "Custom" );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->lib_plat ), 0 );
    g_signal_connect ( app->lib_plat, "changed", G_CALLBACK ( on_lib_filter_changed ), app );

    app->lib_installed_chk = gtk_check_button_new_with_label ( sv_tr ( STR_LIB_INSTALLED_ONLY ) );
    g_signal_connect ( app->lib_installed_chk, "toggled", G_CALLBACK ( on_lib_filter_changed ), app );

    app->lib_view_btn = gtk_button_new_with_label ( sv_tr ( STR_LIB_VIEW_LIST ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->lib_view_btn ), "sv-sec-btn" );
    g_signal_connect ( app->lib_view_btn, "clicked", G_CALLBACK ( on_lib_toggle_view ), app );

    gtk_box_pack_start ( GTK_BOX ( bar ), app->lib_search, TRUE, TRUE, 0 );
    gtk_box_pack_start ( GTK_BOX ( bar ), app->lib_sort, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( bar ), app->lib_plat, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( bar ), app->lib_installed_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( bar ), app->lib_view_btn, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), bar, FALSE, FALSE, 0 );

    app->lib_container_scroll = gtk_scrolled_window_new ( nullptr, nullptr );
    gtk_widget_set_vexpand ( app->lib_container_scroll, TRUE );

    app->lib_content_stack = gtk_stack_new ();
    app->lib_flow          = gtk_flow_box_new ();
    gtk_flow_box_set_selection_mode ( GTK_FLOW_BOX ( app->lib_flow ), GTK_SELECTION_NONE );
    gtk_flow_box_set_column_spacing ( GTK_FLOW_BOX ( app->lib_flow ), 10 );
    gtk_flow_box_set_row_spacing ( GTK_FLOW_BOX ( app->lib_flow ), 10 );

    app->lib_list = gtk_list_box_new ();
    gtk_list_box_set_selection_mode ( GTK_LIST_BOX ( app->lib_list ), GTK_SELECTION_NONE );

    gtk_stack_add_named ( GTK_STACK ( app->lib_content_stack ), app->lib_flow, "grid" );
    gtk_stack_add_named ( GTK_STACK ( app->lib_content_stack ), app->lib_list, "list" );
    gtk_container_add ( GTK_CONTAINER ( app->lib_container_scroll ), app->lib_content_stack );
    gtk_box_pack_start ( GTK_BOX ( vbox ), app->lib_container_scroll, TRUE, TRUE, 0 );
    return vbox;
}

static GtkWidget* build_history_page ( UiApp* app )
{
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* title = gtk_label_new ( sv_tr ( STR_HIST_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( vbox ), title, FALSE, FALSE, 0 );

    GtkWidget* paned = gtk_paned_new ( GTK_ORIENTATION_HORIZONTAL );
    gtk_widget_set_vexpand ( paned, TRUE );

    GtkWidget* l_scr = gtk_scrolled_window_new ( nullptr, nullptr );
    gtk_widget_set_size_request ( l_scr, 260, -1 );
    app->hist_games_list = gtk_list_box_new ();
    g_signal_connect ( app->hist_games_list, "row-selected", G_CALLBACK ( on_hist_game_selected ), app );
    gtk_container_add ( GTK_CONTAINER ( l_scr ), app->hist_games_list );

    GtkWidget* r_scr    = gtk_scrolled_window_new ( nullptr, nullptr );
    app->hist_vers_list = gtk_list_box_new ();
    gtk_list_box_set_selection_mode ( GTK_LIST_BOX ( app->hist_vers_list ), GTK_SELECTION_NONE );
    gtk_container_add ( GTK_CONTAINER ( r_scr ), app->hist_vers_list );

    gtk_paned_pack1 ( GTK_PANED ( paned ), l_scr, FALSE, FALSE );
    gtk_paned_pack2 ( GTK_PANED ( paned ), r_scr, TRUE, FALSE );
    gtk_box_pack_start ( GTK_BOX ( vbox ), paned, TRUE, TRUE, 0 );
    return vbox;
}

static GtkWidget* build_custom_page ( UiApp* app )
{
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 12 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* title = gtk_label_new ( sv_tr ( STR_CUST_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( vbox ), title, FALSE, FALSE, 0 );

    GtkWidget* exp_card = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 10 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( exp_card ), "sv-card" );
    GtkWidget* exp_lbl = gtk_label_new ( sv_tr ( STR_CUST_EXPORT_CARD ) );
    gtk_widget_set_hexpand ( exp_lbl, TRUE );
    gtk_label_set_xalign ( GTK_LABEL ( exp_lbl ), 0.0f );
    GtkWidget* b_exp = gtk_button_new_with_label ( sv_tr ( STR_CUST_EXPORT_ALL_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_exp ), "sv-primary-btn" );
    g_signal_connect ( b_exp, "clicked", G_CALLBACK ( on_export_archive_btn ), app );
    GtkWidget* b_imp = gtk_button_new_with_label ( sv_tr ( STR_CUST_IMPORT_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_imp ), "sv-sec-btn" );
    g_signal_connect ( b_imp, "clicked", G_CALLBACK ( on_import_archive_btn ), app );
    gtk_box_pack_start ( GTK_BOX ( exp_card ), exp_lbl, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( exp_card ), b_imp, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( exp_card ), b_exp, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), exp_card, FALSE, FALSE, 0 );

    GtkWidget* form = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 8 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( form ), "sv-card" );
    app->cust_title_entry = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cust_title_entry ), sv_tr ( STR_CUST_GAME_NAME ) );
    app->cust_proc_entry = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cust_proc_entry ), sv_tr ( STR_CUST_PROC_NAME ) );
    GtkWidget* path_row  = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 6 );
    app->cust_path_entry = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cust_path_entry ), sv_tr ( STR_CUST_SAVE_PATH ) );
    GtkWidget* b_dir = gtk_button_new_with_label ( sv_tr ( STR_CUST_BROWSE_DIR ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_dir ), "sv-sec-btn" );
    g_object_set_data ( G_OBJECT ( b_dir ), "is_dir", GINT_TO_POINTER ( 1 ) );
    g_signal_connect ( b_dir, "clicked", G_CALLBACK ( on_custom_browse ), app );
    GtkWidget* b_file = gtk_button_new_with_label ( sv_tr ( STR_CUST_BROWSE_FILE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_file ), "sv-sec-btn" );
    g_object_set_data ( G_OBJECT ( b_file ), "is_dir", GINT_TO_POINTER ( 0 ) );
    g_signal_connect ( b_file, "clicked", G_CALLBACK ( on_custom_browse ), app );
    gtk_box_pack_start ( GTK_BOX ( path_row ), app->cust_path_entry, TRUE, TRUE, 0 );
    gtk_box_pack_start ( GTK_BOX ( path_row ), b_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( path_row ), b_file, FALSE, FALSE, 0 );

    GtkWidget* b_save = gtk_button_new_with_label ( sv_tr ( STR_CUST_SAVE_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_save ), "sv-primary-btn" );
    g_signal_connect ( b_save, "clicked", G_CALLBACK ( on_custom_save ), app );

    gtk_box_pack_start ( GTK_BOX ( form ), app->cust_title_entry, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( form ), app->cust_proc_entry, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( form ), path_row, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( form ), b_save, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), form, FALSE, FALSE, 0 );

    GtkWidget* scr = gtk_scrolled_window_new ( nullptr, nullptr );
    gtk_widget_set_vexpand ( scr, TRUE );
    app->cust_list_box = gtk_list_box_new ();
    gtk_container_add ( GTK_CONTAINER ( scr ), app->cust_list_box );
    gtk_box_pack_start ( GTK_BOX ( vbox ), scr, TRUE, TRUE, 0 );
    return vbox;
}

static GtkWidget* build_cloud_page ( UiApp* app )
{
    GtkWidget* scr  = gtk_scrolled_window_new ( nullptr, nullptr );
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 12 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* top   = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 10 );
    GtkWidget* title = gtk_label_new ( sv_tr ( STR_CLOUD_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_box_pack_start ( GTK_BOX ( top ), title, FALSE, FALSE, 0 );

    app->cloud_mode_combo = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->cloud_mode_combo ), sv_tr ( STR_CLOUD_MODE_UPLOAD ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->cloud_mode_combo ), sv_tr ( STR_CLOUD_MODE_BIDIR ) );
    gtk_combo_box_set_active (
        GTK_COMBO_BOX ( app->cloud_mode_combo ),
        app->cfg.sync_mode == SV_SYNC_BIDIRECTIONAL ? 1 : 0
    );

    GtkWidget* b_sync = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_SYNC_ALL ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_sync ), "sv-primary-btn" );
    g_object_set_data ( G_OBJECT ( b_sync ), "do_sync", GINT_TO_POINTER ( 1 ) );
    g_signal_connect ( b_sync, "clicked", G_CALLBACK ( on_cloud_save_and_sync ), app );

    gtk_box_pack_end ( GTK_BOX ( top ), b_sync, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), app->cloud_mode_combo, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), top, FALSE, FALSE, 0 );

    app->cloud_status_lbl = gtk_label_new ( sv_tr ( STR_CLOUD_HERO_SUB ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->cloud_status_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->cloud_status_lbl ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( vbox ), app->cloud_status_lbl, FALSE, FALSE, 0 );

    // 1. Google Drive
    GtkWidget* gd_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( gd_card ), "sv-card" );
    app->cloud_gd_chk = gtk_check_button_new_with_label ( "1. Google Drive (Local / GVFS / rclone mount)" );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_gd_chk ), app->cfg.gdrive.enabled );
    app->cloud_gd_dir = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_gd_dir ), "~/GoogleDrive/GameSaver" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_gd_dir ), app->cfg.gdrive.local_sync_dir );
    gtk_box_pack_start ( GTK_BOX ( gd_card ), app->cloud_gd_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gd_card ), app->cloud_gd_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), gd_card, FALSE, FALSE, 0 );

    // 2. OneDrive
    GtkWidget* od_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( od_card ), "sv-card" );
    app->cloud_od_chk = gtk_check_button_new_with_label ( "2. OneDrive (Local / rclone mount)" );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_od_chk ), app->cfg.onedrive.enabled );
    app->cloud_od_dir = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_od_dir ), "~/OneDrive/GameSaver" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_od_dir ), app->cfg.onedrive.local_sync_dir );
    gtk_box_pack_start ( GTK_BOX ( od_card ), app->cloud_od_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( od_card ), app->cloud_od_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), od_card, FALSE, FALSE, 0 );

    // 3. WebDAV
    GtkWidget* wd_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( wd_card ), "sv-card" );
    app->cloud_wd_chk = gtk_check_button_new_with_label ( "3. WebDAV (Nextcloud / Jianguoyun / rclone / curl)" );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_wd_chk ), app->cfg.webdav.enabled );
    app->cloud_wd_url = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_wd_url ), sv_tr ( STR_CLOUD_WD_URL_LBL ) );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_wd_url ), app->cfg.webdav.url );
    app->cloud_wd_user = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_wd_user ), sv_tr ( STR_CLOUD_WD_USER_LBL ) );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_wd_user ), app->cfg.webdav.username );
    app->cloud_wd_pass = gtk_entry_new ();
    gtk_entry_set_visibility ( GTK_ENTRY ( app->cloud_wd_pass ), FALSE );
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_wd_pass ), sv_tr ( STR_CLOUD_WD_PASS_LBL ) );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_wd_pass ), app->cfg.webdav.password );

    GtkWidget* wd_btns = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* b_test  = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_TEST_CONN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_test ), "sv-sec-btn" );
    g_signal_connect ( b_test, "clicked", G_CALLBACK ( on_cloud_test_webdav ), app );
    GtkWidget* b_save = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_SAVE_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_save ), "sv-primary-btn" );
    g_object_set_data ( G_OBJECT ( b_save ), "do_sync", GINT_TO_POINTER ( 0 ) );
    g_signal_connect ( b_save, "clicked", G_CALLBACK ( on_cloud_save_and_sync ), app );
    gtk_box_pack_start ( GTK_BOX ( wd_btns ), b_test, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_btns ), b_save, FALSE, FALSE, 0 );

    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_url, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_user, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_pass, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), wd_btns, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), wd_card, FALSE, FALSE, 0 );

    gtk_container_add ( GTK_CONTAINER ( scr ), vbox );
    return scr;
}

static GtkWidget* build_logs_page ( UiApp* app )
{
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* top   = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* title = gtk_label_new ( sv_tr ( STR_LOG_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_box_pack_start ( GTK_BOX ( top ), title, FALSE, FALSE, 0 );

    app->log_filter_combo = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->log_filter_combo ), sv_tr ( STR_LOG_FILTER_ALL ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->log_filter_combo ), sv_tr ( STR_LOG_FILTER_INFO ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->log_filter_combo ), sv_tr ( STR_LOG_FILTER_WARN ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->log_filter_combo ), sv_tr ( STR_LOG_FILTER_ERR ) );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->log_filter_combo ), 0 );
    g_signal_connect ( app->log_filter_combo, "changed", G_CALLBACK ( on_logs_refresh ), app );

    GtkWidget* b_ref = gtk_button_new_with_label ( sv_tr ( STR_LOG_REFRESH ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_ref ), "sv-sec-btn" );
    g_signal_connect ( b_ref, "clicked", G_CALLBACK ( on_logs_refresh ), app );

    GtkWidget* b_clr = gtk_button_new_with_label ( sv_tr ( STR_LOG_CLEAR ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_clr ), "sv-sec-btn" );
    g_signal_connect ( b_clr, "clicked", G_CALLBACK ( on_logs_clear ), app );

    gtk_box_pack_end ( GTK_BOX ( top ), b_clr, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), b_ref, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), app->log_filter_combo, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), top, FALSE, FALSE, 0 );

    GtkWidget* scr = gtk_scrolled_window_new ( nullptr, nullptr );
    gtk_widget_set_vexpand ( scr, TRUE );
    app->log_text_view = gtk_text_view_new ();
    gtk_text_view_set_editable ( GTK_TEXT_VIEW ( app->log_text_view ), FALSE );
    gtk_container_add ( GTK_CONTAINER ( scr ), app->log_text_view );
    gtk_box_pack_start ( GTK_BOX ( vbox ), scr, TRUE, TRUE, 0 );
    return vbox;
}

static GtkWidget* build_settings_page ( UiApp* app )
{
    GtkWidget* vbox = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 12 );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 16 );

    GtkWidget* title = gtk_label_new ( sv_tr ( STR_SET_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( vbox ), title, FALSE, FALSE, 0 );

    // Agent card
    GtkWidget* ag_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 8 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ag_card ), "sv-card" );
    GtkWidget* ag_hdr = gtk_label_new ( sv_tr ( STR_SET_AGENT_CARD ) );
    gtk_label_set_xalign ( GTK_LABEL ( ag_hdr ), 0.0f );
    app->set_agent_lbl = gtk_label_new ( sv_tr ( STR_AGENT_STOPPED ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->set_agent_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->set_agent_lbl ), 0.0f );
    GtkWidget* ag_btns = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    static const struct
    {
        const char* cmd;
        SvStrId     lbl;
    } acmds[] = {
        { "START", STR_SET_AGENT_START },
        { "STOP", STR_SET_AGENT_STOP },
        { "PAUSE", STR_SET_AGENT_PAUSE },
        { "RESUME", STR_SET_AGENT_RESUME },
    };
    for ( size_t i = 0; i < 4; ++i )
    {
        GtkWidget* b = gtk_button_new_with_label ( sv_tr ( acmds[ i ].lbl ) );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( b ), i == 0 ? "sv-primary-btn" : "sv-sec-btn" );
        g_object_set_data ( G_OBJECT ( b ), "cmd", (gpointer) acmds[ i ].cmd );
        g_signal_connect ( b, "clicked", G_CALLBACK ( on_agent_cmd ), app );
        gtk_box_pack_start ( GTK_BOX ( ag_btns ), b, FALSE, FALSE, 0 );
    }
    gtk_box_pack_start ( GTK_BOX ( ag_card ), ag_hdr, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( ag_card ), app->set_agent_lbl, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( ag_card ), ag_btns, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), ag_card, FALSE, FALSE, 0 );

    // General card
    GtkWidget* gen_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 8 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( gen_card ), "sv-card" );
    GtkWidget* l_row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    gtk_box_pack_start ( GTK_BOX ( l_row ), gtk_label_new ( sv_tr ( STR_SET_LANGUAGE ) ), FALSE, FALSE, 0 );
    app->set_lang_combo = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->set_lang_combo ), "简体中文" );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->set_lang_combo ), "English" );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->set_lang_combo ), sv_i18n_get_lang () == SV_LANG_EN ? 1 : 0 );
    gtk_box_pack_start ( GTK_BOX ( l_row ), app->set_lang_combo, FALSE, FALSE, 0 );

    app->set_backup_dir = gtk_entry_new ();
    gtk_entry_set_text ( GTK_ENTRY ( app->set_backup_dir ), app->cfg.backup_dir );

    GtkWidget* m_row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    gtk_box_pack_start ( GTK_BOX ( m_row ), gtk_label_new ( sv_tr ( STR_SET_MAX_BACKUPS ) ), FALSE, FALSE, 0 );
    app->set_max_spin = gtk_spin_button_new_with_range ( 1, 100, 1 );
    gtk_spin_button_set_value ( GTK_SPIN_BUTTON ( app->set_max_spin ), app->cfg.max_backups );
    gtk_box_pack_start ( GTK_BOX ( m_row ), app->set_max_spin, FALSE, FALSE, 0 );

    app->set_autosync_chk = gtk_check_button_new_with_label ( sv_tr ( STR_SET_AUTO_SYNC ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->set_autosync_chk ), app->cfg.auto_sync_after_backup );
    app->set_allacct_chk = gtk_check_button_new_with_label ( sv_tr ( STR_SET_ALL_ACCOUNTS ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->set_allacct_chk ), app->cfg.backup_all_accounts );

    GtkWidget* b_save = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_SAVE_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_save ), "sv-primary-btn" );
    g_signal_connect ( b_save, "clicked", G_CALLBACK ( on_settings_save ), app );

    gtk_box_pack_start ( GTK_BOX ( gen_card ), l_row, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), gtk_label_new ( sv_tr ( STR_SET_BACKUP_DIR ) ), FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_backup_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), m_row, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_autosync_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_allacct_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), b_save, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), gen_card, FALSE, FALSE, 0 );

    GtkWidget* about = gtk_label_new ( sv_tr ( STR_SET_ABOUT_CARD ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( about ), "sv-muted" );
    gtk_box_pack_end ( GTK_BOX ( vbox ), about, FALSE, FALSE, 0 );
    return vbox;
}

static gboolean poll_ui_ipc_cb ( gpointer user_data )
{
    UiApp* app = (UiApp*) user_data;
    if ( app->ipc_srv_fd < 0 )
        return TRUE;
    int cfd = accept ( app->ipc_srv_fd, nullptr, nullptr );
    if ( cfd >= 0 )
    {
        char    buf[ 64 ] = "";
        ssize_t r         = read ( cfd, buf, sizeof ( buf ) - 1 );
        if ( r > 0 && strncmp ( buf, "RAISE", 5 ) == 0 && app->window )
        {
            gtk_window_present ( GTK_WINDOW ( app->window ) );
        }
        close ( cfd );
    }
    return TRUE;
}

static int setup_ui_socket ( const char* sock_path )
{
    char parent[ SV_MAX_PATH ];
    sv_path_dirname ( parent, sizeof ( parent ), sock_path );
    if ( parent[ 0 ] )
        sv_ensure_dir ( parent );
    unlink ( sock_path );
    int fd = socket ( AF_UNIX, SOCK_STREAM, 0 );
    if ( fd < 0 )
        return -1;
    struct sockaddr_un addr = { 0 };
    addr.sun_family         = AF_UNIX;
    if ( strlen ( sock_path ) >= sizeof ( addr.sun_path ) )
    {
        close ( fd );
        return -1;
    }
    sv_strlcpy ( addr.sun_path, sock_path, sizeof ( addr.sun_path ) );
    if ( bind ( fd, (struct sockaddr*) &addr, sizeof ( addr ) ) != 0 || listen ( fd, 4 ) != 0 )
    {
        close ( fd );
        return -1;
    }
    int flags = fcntl ( fd, F_GETFL, 0 );
    if ( flags >= 0 )
        fcntl ( fd, F_SETFL, flags | O_NONBLOCK );
    return fd;
}

static void build_main_window ( UiApp* app )
{
    apply_css ();
    app->window = gtk_window_new ( GTK_WINDOW_TOPLEVEL );
    gtk_window_set_title ( GTK_WINDOW ( app->window ), "GameSaver" );
    gtk_window_set_default_size ( GTK_WINDOW ( app->window ), 1120, 720 );

    GtkWidget* outer = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 0 );
    GtkWidget* hbox  = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 0 );
    gtk_widget_set_vexpand ( hbox, TRUE );

    // Sidebar
    GtkWidget* sidebar = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( sidebar ), "sv-sidebar" );
    gtk_widget_set_size_request ( sidebar, 210, -1 );

    GtkWidget* brand = gtk_label_new ( "GameSaver" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( brand ), "sv-brand-title" );
    gtk_label_set_xalign ( GTK_LABEL ( brand ), 0.0f );
    GtkWidget* bsub = gtk_label_new ( sv_tr ( STR_APP_SUBTITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( bsub ), "sv-brand-sub" );
    gtk_label_set_xalign ( GTK_LABEL ( bsub ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( sidebar ), brand, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( sidebar ), bsub, FALSE, FALSE, 8 );

    app->stack = gtk_stack_new ();
    gtk_stack_set_transition_type ( GTK_STACK ( app->stack ), GTK_STACK_TRANSITION_TYPE_CROSSFADE );
    gtk_stack_set_transition_duration ( GTK_STACK ( app->stack ), 120 );

    static const struct
    {
        const char* name;
        SvStrId     lbl;
    } tabs[] = {
        { "library", STR_NAV_LIBRARY },
        { "history", STR_NAV_HISTORY },
        { "custom", STR_NAV_CUSTOM },
        { "cloud", STR_NAV_CLOUD },
        { "logs", STR_NAV_LOGS },
        { "settings", STR_NAV_SETTINGS },
    };
    GSList* grp = nullptr;
    for ( size_t i = 0; i < 6; ++i )
    {
        GtkWidget* rb = gtk_radio_button_new_with_label ( grp, sv_tr ( tabs[ i ].lbl ) );
        grp           = gtk_radio_button_get_group ( GTK_RADIO_BUTTON ( rb ) );
        gtk_toggle_button_set_mode ( GTK_TOGGLE_BUTTON ( rb ), FALSE );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( rb ), "sv-nav-btn" );
        g_object_set_data ( G_OBJECT ( rb ), "page", (gpointer) tabs[ i ].name );
        g_signal_connect ( rb, "toggled", G_CALLBACK ( on_nav_toggled ), app );
        gtk_box_pack_start ( GTK_BOX ( sidebar ), rb, FALSE, FALSE, 0 );
    }

    app->agent_badge = gtk_label_new ( sv_tr ( STR_AGENT_STOPPED ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->agent_badge ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->agent_badge ), 0.0f );
    gtk_box_pack_end ( GTK_BOX ( sidebar ), app->agent_badge, FALSE, FALSE, 4 );

    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_library_page ( app ), "library" );
    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_history_page ( app ), "history" );
    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_custom_page ( app ), "custom" );
    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_cloud_page ( app ), "cloud" );
    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_logs_page ( app ), "logs" );
    gtk_stack_add_named ( GTK_STACK ( app->stack ), build_settings_page ( app ), "settings" );

    gtk_box_pack_start ( GTK_BOX ( hbox ), sidebar, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( hbox ), app->stack, TRUE, TRUE, 0 );

    app->status_label = gtk_label_new ( "Ready" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->status_label ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->status_label ), 0.0f );
    gtk_widget_set_margin_start ( app->status_label, 12 );
    gtk_widget_set_margin_bottom ( app->status_label, 6 );

    gtk_box_pack_start ( GTK_BOX ( outer ), hbox, TRUE, TRUE, 0 );
    gtk_box_pack_start ( GTK_BOX ( outer ), app->status_label, FALSE, FALSE, 0 );
    gtk_container_add ( GTK_CONTAINER ( app->window ), outer );
}

static void init_app_data ( UiApp* app )
{
    memset ( app, 0, sizeof ( *app ) );
    app->ipc_srv_fd = -1;
    sv_config_load ( &app->cfg, nullptr );
    sv_launcher_init ( &app->launcher );
    sv_gamedb_init ( &app->db );
    sv_gamedb_load ( &app->db, app->cfg.db_path );
}

static void free_app_data ( UiApp* app )
{
    sv_backup_groups_free ( app->groups, app->group_count );
    sv_detected_games_free ( app->games, app->game_count );
    sv_game_entries_free ( app->custom_games, app->custom_count );
    sv_gamedb_free ( &app->db );
    sv_launcher_free ( &app->launcher );
}

int sv_ui_run ( int argc, char** argv )
{
    char lock_path[ SV_MAX_PATH ], sock_path[ SV_MAX_PATH ];
    sv_ui_lock_path ( lock_path, sizeof ( lock_path ) );
    sv_ui_socket_path ( sock_path, sizeof ( sock_path ) );

    int lock_fd = sv_acquire_flock ( lock_path );
    if ( lock_fd < 0 )
    {
        sv_ui_send_raise ();
        return 0;
    }

    if ( !gtk_init_check ( &argc, &argv ) )
    {
        sv_release_flock ( lock_fd );
        fprintf ( stderr, "Cannot open GTK3 display. Run CLI commands (gamesaver --help) or set DISPLAY.\n" );
        return 1;
    }

    UiApp app;
    init_app_data ( &app );
    g_active_ui    = &app;
    app.ipc_srv_fd = setup_ui_socket ( sock_path );

    build_main_window ( &app );
    g_signal_connect ( app.window, "destroy", G_CALLBACK ( gtk_main_quit ), nullptr );
    if ( app.ipc_srv_fd >= 0 )
    {
        g_timeout_add ( 250, poll_ui_ipc_cb, &app );
    }

    rescan_games ( &app );
    populate_custom_list ( &app );
    refresh_agent_status ( &app );
    gtk_widget_show_all ( app.window );

    gtk_main ();

    g_active_ui = nullptr;
    if ( app.ipc_srv_fd >= 0 )
    {
        close ( app.ipc_srv_fd );
        unlink ( sock_path );
    }
    sv_release_flock ( lock_fd );
    free_app_data ( &app );
    return 0;
}

int sv_ui_self_test ( int argc, char** argv )
{
    UiApp app;
    init_app_data ( &app );
    sv_launcher_detect ( &app.launcher );
    sv_custom_games_load ( nullptr, &app.custom_games, &app.custom_count );
    sv_scan_games (
        &app.db,
        &app.launcher,
        &app.cfg,
        app.custom_games,
        app.custom_count,
        false,
        &app.games,
        &app.game_count
    );

    bool gui_realized = false;
    bool has_display  = gtk_init_check ( &argc, &argv );
    if ( has_display )
    {
        build_main_window ( &app );
        populate_library ( &app );
        reload_backups ( &app );
        populate_custom_list ( &app );
        refresh_logs_view ( &app );
        refresh_agent_status ( &app );
        gtk_widget_show_all ( app.window );
        while ( gtk_events_pending () )
            gtk_main_iteration ();
        gui_realized = gtk_widget_get_realized ( app.window );
        gtk_widget_destroy ( app.window );
        while ( gtk_events_pending () )
            gtk_main_iteration ();
    }

    if ( !app.db.count || ( has_display && !gui_realized ) )
    {
        fprintf (
            stderr,
            "gamesaver --self-test FAIL (db_entries=%zu, gui_realized=%d)\n",
            app.db.count,
            gui_realized
        );
        free_app_data ( &app );
        return 1;
    }
    printf (
        "gamesaver --self-test PASS (version=%s, db_entries=%zu, detected=%zu, gui=%s)\n",
        SV_APP_VERSION,
        app.db.count,
        app.game_count,
        gui_realized ? "gtk3-realized" : "headless-core"
    );
    free_app_data ( &app );
    return 0;
}
