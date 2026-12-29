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
    GtkWidget* hist_nav;
    GtkWidget* hist_games_list;
    GtkWidget* hist_vers_list;
    char       selected_hist_gid[ SV_MAX_ID ];

    // Custom games widgets
    GtkWidget* cust_title_entry;
    GtkWidget* cust_proc_entry;
    GtkWidget* cust_path_entry;
    GtkWidget* cust_list_box;

    // Cloud widgets
    GtkWidget* cloud_mode_btns[ 3 ];
    GtkWidget* cloud_sync_all_btn;
    GtkWidget* cloud_mode_hint_lbl;
    GtkWidget* cloud_gd_dir;
    GtkWidget* cloud_gd_chk;
    GtkWidget* cloud_od_dir;
    GtkWidget* cloud_od_chk;
    GtkWidget* cloud_wd_chk;
    GtkWidget* cloud_wd_url;
    GtkWidget* cloud_wd_user;
    GtkWidget* cloud_wd_pass;
    GtkWidget* cloud_rc_chk;
    GtkWidget* cloud_rc_remote;
    GtkWidget* cloud_rc_cfg;
    GtkWidget* cloud_status_lbl;
    GtkWidget* schedule_enabled;
    GtkWidget* schedule_action;
    GtkWidget* schedule_type;
    GtkWidget* schedule_time;
    GtkWidget* schedule_interval;
    GtkWidget* schedule_hour;
    GtkWidget* schedule_minute;
    GtkWidget* set_db_update;

    // Settings / Agent widgets
    GtkWidget* set_agent_lbl;
    GtkWidget* set_lang_combo;
    GtkWidget* set_backup_dir;
    GtkWidget* set_max_spin;
    GtkWidget* set_log_days_spin;
    GtkWidget* set_log_mb_spin;
    GtkWidget* set_conc_local_spin;
    GtkWidget* set_conc_up_spin;
    GtkWidget* set_conc_dn_spin;
    GtkWidget* set_autostart_chk;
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
    "button, button:active, button:checked, button:hover, combobox button, spinbutton button { background-image: none; "
    "box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; }\n"
    "button:disabled { opacity: 0.55; }\n"
    "list, list row, flowboxchild { background-color: transparent; color: #F1F5F9; }\n"
    "list row:selected { background-color: #1F3766; border-radius: 6px; }\n"
    "spinbutton entry, spinbutton button { border: none; color: #E2E8F0; background-color: transparent; padding: 0 "
    "4px; }\n"
    "spinbutton button:hover { background-color: #294675; }\n"
    "combobox button, combobox button:hover, combobox button:checked { color: #F1F5F9; background-color: #1D2638; }\n"
    "dialog.sv-modal > box { padding: 0 8px 10px; }\n"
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
    "textview, textview text { background-color: #0B0E14; color: #CBD5E1; font-family: monospace; font-size: 12px; }\n"
    "dialog.sv-modal, dialog.sv-modal > box { background-color: #131824; color: #F1F5F9; }\n"
    ".sv-modal-card { background-color: #171E2E; border: 1px solid #2A3854; border-radius: 12px; padding: 18px; }\n"
    ".sv-modal-title { font-size: 17px; font-weight: 700; color: #F8FAFC; }\n"
    ".sv-warn-box { background-color: #2C1E12; border: 1px solid #D97706; border-radius: 8px; padding: 8px 12px; "
    "color: #FCD34D; font-size: 12px; }\n"
    ".sv-danger-btn { background-color: #DC2626; color: #FFFFFF; border-radius: 7px; padding: 6px 14px; border: none; "
    "font-weight: 600; }\n"
    ".sv-danger-btn:hover { background-color: #EF4444; }\n"
    ".sv-seg-box { background-color: #111622; border: 1px solid #26344D; border-radius: 8px; padding: 3px; }\n"
    ".sv-seg-btn { background: transparent; border: none; border-radius: 6px; padding: 5px 12px; color: #94A3B8; "
    "font-weight: 600; }\n"
    ".sv-seg-btn:checked { background-color: #2563EB; color: #FFFFFF; }\n"
    ".sv-section-hdr { font-size: 14px; font-weight: 700; color: #E2E8F0; }\n";

static void apply_css ( void )
{
    g_object_set ( gtk_settings_get_default (), "gtk-application-prefer-dark-theme", TRUE, nullptr );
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

static void rescan_games ( UiApp* app );

static bool run_styled_confirm_modal (
    GtkWindow*  parent,
    const char* title_txt,
    const char* meta_line,
    const char* body_txt,
    const char* warn_txt,
    const char* confirm_txt,
    bool        is_danger
)
{
    GtkWidget* dlg = gtk_dialog_new ();
    gtk_window_set_title ( GTK_WINDOW ( dlg ), title_txt ? title_txt : "Game Saver" );
    if ( parent )
    {
        gtk_window_set_transient_for ( GTK_WINDOW ( dlg ), parent );
        gtk_window_set_modal ( GTK_WINDOW ( dlg ), TRUE );
    }
    gtk_window_set_resizable ( GTK_WINDOW ( dlg ), FALSE );
    gtk_window_set_default_size ( GTK_WINDOW ( dlg ), 460, -1 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( dlg ), "sv-modal" );

    GtkWidget* content = gtk_dialog_get_content_area ( GTK_DIALOG ( dlg ) );
    gtk_container_set_border_width ( GTK_CONTAINER ( content ), 14 );

    GtkWidget* card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( card ), "sv-modal-card" );

    GtkWidget* hdr = gtk_label_new ( title_txt ? title_txt : "" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( hdr ), "sv-modal-title" );
    gtk_label_set_xalign ( GTK_LABEL ( hdr ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( card ), hdr, FALSE, FALSE, 0 );

    if ( meta_line && meta_line[ 0 ] )
    {
        GtkWidget* ml = gtk_label_new ( meta_line );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( ml ), "sv-muted" );
        gtk_label_set_xalign ( GTK_LABEL ( ml ), 0.0f );
        gtk_label_set_line_wrap ( GTK_LABEL ( ml ), TRUE );
        gtk_label_set_max_width_chars ( GTK_LABEL ( ml ), 54 );
        gtk_box_pack_start ( GTK_BOX ( card ), ml, FALSE, FALSE, 0 );
    }

    if ( warn_txt && warn_txt[ 0 ] )
    {
        GtkWidget* wl = gtk_label_new ( warn_txt );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( wl ), "sv-warn-box" );
        gtk_label_set_xalign ( GTK_LABEL ( wl ), 0.0f );
        gtk_label_set_line_wrap ( GTK_LABEL ( wl ), TRUE );
        gtk_label_set_max_width_chars ( GTK_LABEL ( wl ), 54 );
        gtk_box_pack_start ( GTK_BOX ( card ), wl, FALSE, FALSE, 0 );
    }

    if ( body_txt && body_txt[ 0 ] )
    {
        GtkWidget* bl = gtk_label_new ( body_txt );
        gtk_label_set_xalign ( GTK_LABEL ( bl ), 0.0f );
        gtk_label_set_line_wrap ( GTK_LABEL ( bl ), TRUE );
        gtk_label_set_max_width_chars ( GTK_LABEL ( bl ), 54 );
        gtk_box_pack_start ( GTK_BOX ( card ), bl, FALSE, FALSE, 0 );
    }

    GtkWidget* act_cancel =
        gtk_dialog_add_button ( GTK_DIALOG ( dlg ), sv_tr ( STR_MODAL_CANCEL ), GTK_RESPONSE_CANCEL );
    GtkWidget* act_ok =
        gtk_dialog_add_button ( GTK_DIALOG ( dlg ), confirm_txt ? confirm_txt : "OK", GTK_RESPONSE_ACCEPT );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( act_cancel ), "sv-sec-btn" );
    gtk_style_context_add_class (
        gtk_widget_get_style_context ( act_ok ),
        is_danger ? "sv-danger-btn" : "sv-primary-btn"
    );

    gtk_widget_set_margin_bottom ( card, 10 );
    gtk_box_pack_start ( GTK_BOX ( content ), card, TRUE, TRUE, 0 );
    gtk_widget_show_all ( dlg );
    int resp = gtk_dialog_run ( GTK_DIALOG ( dlg ) );
    gtk_widget_destroy ( dlg );
    return resp == GTK_RESPONSE_ACCEPT;
}

typedef struct GameDetailsCtx
{
    UiApp*     app;
    char       game_id[ SV_MAX_ID ];
    GtkWidget* dlg;
    GtkWidget* save_lbl;
    GtkWidget* inst_lbl;
    GtkWidget* ov_lbl;
    GtkWidget* mon_chk;
} GameDetailsCtx;

static const SvDetectedGame* find_detected_game_by_id ( const UiApp* app, const char* gid )
{
    if ( !app || !gid )
        return nullptr;
    for ( size_t i = 0; i < app->game_count; ++i )
    {
        if ( strcmp ( app->games[ i ].entry.id, gid ) == 0 )
            return &app->games[ i ];
    }
    return nullptr;
}

static void refresh_game_details_labels ( GameDetailsCtx* ctx )
{
    const SvDetectedGame* g = find_detected_game_by_id ( ctx->app, ctx->game_id );
    if ( !g )
        return;

    char save_buf[ SV_MAX_PATH * 2 ] = "";
    if ( g->path_count > 0 )
    {
        for ( size_t i = 0; i < g->path_count && i < 3; ++i )
        {
            if ( i > 0 )
                strncat ( save_buf, "\n", sizeof ( save_buf ) - strlen ( save_buf ) - 1 );
            strncat ( save_buf, g->paths[ i ].resolved, sizeof ( save_buf ) - strlen ( save_buf ) - 1 );
        }
    }
    else
    {
        sv_strlcpy ( save_buf, sv_tr ( STR_LIB_NONE ), sizeof ( save_buf ) );
    }
    gtk_label_set_text ( GTK_LABEL ( ctx->save_lbl ), save_buf );

    const char* inst = g->entry.install_path[ 0 ] ? g->entry.install_path : sv_tr ( STR_MODAL_INSTALL_NOT_FOUND );
    gtk_label_set_text ( GTK_LABEL ( ctx->inst_lbl ), inst );

    char sz[ 32 ], bk[ 64 ], ov[ 1024 ];
    sv_format_size ( g->save_size, sz, sizeof ( sz ) );
    if ( g->latest_backup_str[ 0 ] )
        sv_format_version_display ( g->latest_backup_str, bk, sizeof ( bk ) );
    else
        sv_strlcpy ( bk, sv_tr ( STR_LIB_NONE ), sizeof ( bk ) );
    snprintf (
        ov,
        sizeof ( ov ),
        "%s: %s   |   %s: %s",
        sv_tr ( STR_LIB_SAVE_LBL ),
        sz,
        sv_tr ( STR_LIB_LATEST_BACKUP_LBL ),
        bk
    );
    if ( sv_game_has_mixed_progress ( g ) )
    {
        g_strlcat ( ov, "\n", sizeof ( ov ) );
        g_strlcat ( ov, sv_tr ( STR_MIXED_RESTORE ), sizeof ( ov ) );
        gtk_label_set_line_wrap ( GTK_LABEL ( ctx->ov_lbl ), TRUE );
    }
    gtk_label_set_text ( GTK_LABEL ( ctx->ov_lbl ), ov );
}

static void on_details_mon_toggled ( GtkToggleButton* tb, gpointer user_data )
{
    GameDetailsCtx* ctx = (GameDetailsCtx*) user_data;
    bool            en  = gtk_toggle_button_get_active ( tb );
    SvStrList       en_ids, dis_ids;
    sv_strlist_init ( &en_ids );
    sv_strlist_init ( &dis_ids );
    sv_monitor_prefs_load ( nullptr, &en_ids, &dis_ids );

    SvStrList new_en, new_dis;
    sv_strlist_init ( &new_en );
    sv_strlist_init ( &new_dis );
    for ( size_t i = 0; i < en_ids.count; ++i )
        if ( sv_strcasecmp ( en_ids.items[ i ], ctx->game_id ) != 0 )
            sv_strlist_push ( &new_en, en_ids.items[ i ] );
    for ( size_t i = 0; i < dis_ids.count; ++i )
        if ( sv_strcasecmp ( dis_ids.items[ i ], ctx->game_id ) != 0 )
            sv_strlist_push ( &new_dis, dis_ids.items[ i ] );
    if ( en )
        sv_strlist_push_unique_ci ( &new_en, ctx->game_id );
    else
        sv_strlist_push_unique_ci ( &new_dis, ctx->game_id );

    sv_monitor_prefs_save ( nullptr, &new_en, &new_dis );
    sv_strlist_free ( &en_ids );
    sv_strlist_free ( &dis_ids );
    sv_strlist_free ( &new_en );
    sv_strlist_free ( &new_dis );
    sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    rescan_games ( ctx->app );
}

static void on_details_change_dir ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    GameDetailsCtx*       ctx = (GameDetailsCtx*) user_data;
    const SvDetectedGame* g   = find_detected_game_by_id ( ctx->app, ctx->game_id );
    if ( !g )
        return;

    GtkFileChooserNative* fc = gtk_file_chooser_native_new (
        sv_tr ( STR_MODAL_CHANGE_DIR ),
        GTK_WINDOW ( ctx->dlg ),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "Select",
        sv_tr ( STR_MODAL_CANCEL )
    );
    if ( gtk_native_dialog_run ( GTK_NATIVE_DIALOG ( fc ) ) == GTK_RESPONSE_ACCEPT )
    {
        char* folder = gtk_file_chooser_get_filename ( GTK_FILE_CHOOSER ( fc ) );
        if ( folder )
        {
            if ( sv_validate_game_install_dir ( folder, &g->entry.win_templates, &g->entry.exe_names ) )
            {
                sv_config_set_install_override ( &ctx->app->cfg, ctx->game_id, folder );
                sv_config_save ( &ctx->app->cfg, nullptr );
                rescan_games ( ctx->app );
                refresh_game_details_labels ( ctx );
            }
            else
            {
                set_status ( ctx->app, "Selected folder does not match game executables or save layout." );
            }
            g_free ( folder );
        }
    }
    g_object_unref ( fc );
}

static void on_details_reset_dir ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    GameDetailsCtx* ctx = (GameDetailsCtx*) user_data;
    if ( sv_config_clear_install_override ( &ctx->app->cfg, ctx->game_id ) )
    {
        sv_config_save ( &ctx->app->cfg, nullptr );
        rescan_games ( ctx->app );
        refresh_game_details_labels ( ctx );
    }
}

static void on_details_sync_game ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    GameDetailsCtx* ctx = (GameDetailsCtx*) user_data;
    int             up = 0, dn = 0;
    char            err[ 256 ] = "", msg[ 320 ];
    SvStatus        st         = sv_cloud_sync_game_with_db (
        &ctx->app->cfg,
        &ctx->app->db,
        &ctx->app->launcher,
        ctx->app->custom_games,
        ctx->app->custom_count,
        SV_CLOUD_NONE,
        ctx->app->cfg.sync_mode,
        ctx->game_id,
        nullptr,
        nullptr,
        &up,
        &dn,
        err,
        sizeof ( err )
    );
    rescan_games ( ctx->app );
    refresh_game_details_labels ( ctx );
    snprintf (
        msg,
        sizeof ( msg ),
        st == SV_OK ? "Synced %s (%d up, %d down)" : "Sync error: %s",
        st == SV_OK ? ctx->game_id : err,
        up,
        dn
    );
    set_status ( ctx->app, msg );
}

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
    snprintf ( msg, sizeof ( msg ), sv_tr ( STR_SCANNED_F ), app->game_count, app->db.count );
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
                    sv_cloud_sync_game_with_db (
                        &app->cfg,
                        &app->db,
                        &app->launcher,
                        app->custom_games,
                        app->custom_count,
                        SV_CLOUD_NONE,
                        app->cfg.sync_mode,
                        gid,
                        nullptr,
                        nullptr,
                        &up,
                        &dn,
                        err,
                        sizeof ( err )
                    );
                }
                snprintf (
                    msg,
                    sizeof ( msg ),
                    "%s: %s (%s)",
                    sv_game_display_name ( &app->games[ i ].entry ),
                    ver,
                    sv_tr ( created ? STR_LIB_BACKUP_OK : STR_LIB_UNCHANGED )
                );
                if ( err[ 0 ] )
                    sv_strlcpy ( msg, err, sizeof ( msg ) );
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
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->hist_nav ), TRUE );
}

static int             g_sort_cmp_ctx = 0;
static SvDetectedGame* g_sort_arr     = nullptr;

static void on_game_details_clicked ( GtkButton* btn, gpointer user_data )
{
    UiApp*      app = (UiApp*) user_data;
    const char* gid = (const char*) g_object_get_data ( G_OBJECT ( btn ), "game_id" );
    if ( !gid )
        return;
    const SvDetectedGame* g = find_detected_game_by_id ( app, gid );
    if ( !g )
        return;

    GameDetailsCtx ctx = { 0 };
    ctx.app            = app;
    sv_strlcpy ( ctx.game_id, gid, sizeof ( ctx.game_id ) );

    ctx.dlg = gtk_dialog_new ();
    gtk_window_set_title ( GTK_WINDOW ( ctx.dlg ), sv_tr ( STR_MODAL_GAME_DETAILS_TITLE ) );
    gtk_window_set_transient_for ( GTK_WINDOW ( ctx.dlg ), GTK_WINDOW ( app->window ) );
    gtk_window_set_modal ( GTK_WINDOW ( ctx.dlg ), TRUE );
    gtk_window_set_default_size ( GTK_WINDOW ( ctx.dlg ), 580, -1 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ctx.dlg ), "sv-modal" );

    GtkWidget* content = gtk_dialog_get_content_area ( GTK_DIALOG ( ctx.dlg ) );
    gtk_container_set_border_width ( GTK_CONTAINER ( content ), 14 );

    GtkWidget* card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( card ), "sv-modal-card" );

    GtkWidget* hdr_row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* t_lbl   = gtk_label_new ( sv_game_display_name ( &g->entry ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( t_lbl ), "sv-modal-title" );
    gtk_label_set_xalign ( GTK_LABEL ( t_lbl ), 0.0f );
    GtkWidget* p_lbl = gtk_label_new ( g->entry.platform );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( p_lbl ), "sv-pill" );
    gtk_box_pack_start ( GTK_BOX ( hdr_row ), t_lbl, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( hdr_row ), p_lbl, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), hdr_row, FALSE, FALSE, 0 );

    GtkWidget* sp_hdr = gtk_label_new ( sv_tr ( STR_MODAL_SAVE_PATH ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( sp_hdr ), "sv-section-hdr" );
    gtk_label_set_xalign ( GTK_LABEL ( sp_hdr ), 0.0f );
    ctx.save_lbl = gtk_label_new ( "" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ctx.save_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( ctx.save_lbl ), 0.0f );
    gtk_label_set_selectable ( GTK_LABEL ( ctx.save_lbl ), TRUE );
    gtk_label_set_line_wrap ( GTK_LABEL ( ctx.save_lbl ), TRUE );
    gtk_box_pack_start ( GTK_BOX ( card ), sp_hdr, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), ctx.save_lbl, FALSE, FALSE, 0 );

    GtkWidget* ip_hdr = gtk_label_new ( sv_tr ( STR_MODAL_INSTALL_PATH ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ip_hdr ), "sv-section-hdr" );
    gtk_label_set_xalign ( GTK_LABEL ( ip_hdr ), 0.0f );
    ctx.inst_lbl = gtk_label_new ( "" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ctx.inst_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( ctx.inst_lbl ), 0.0f );
    gtk_label_set_selectable ( GTK_LABEL ( ctx.inst_lbl ), TRUE );
    gtk_label_set_line_wrap ( GTK_LABEL ( ctx.inst_lbl ), TRUE );

    GtkWidget* ip_btns  = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* b_chgdir = gtk_button_new_with_label ( sv_tr ( STR_MODAL_CHANGE_DIR ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_chgdir ), "sv-sec-btn" );
    g_signal_connect ( b_chgdir, "clicked", G_CALLBACK ( on_details_change_dir ), &ctx );
    GtkWidget* b_rstdir = gtk_button_new_with_label ( sv_tr ( STR_MODAL_RESET_DIR ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_rstdir ), "sv-sec-btn" );
    g_signal_connect ( b_rstdir, "clicked", G_CALLBACK ( on_details_reset_dir ), &ctx );
    gtk_box_pack_start ( GTK_BOX ( ip_btns ), b_chgdir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( ip_btns ), b_rstdir, FALSE, FALSE, 0 );

    gtk_box_pack_start ( GTK_BOX ( card ), ip_hdr, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), ctx.inst_lbl, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), ip_btns, FALSE, FALSE, 0 );

    GtkWidget* ov_hdr = gtk_label_new ( sv_tr ( STR_MODAL_BACKUP_OVERVIEW ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ov_hdr ), "sv-section-hdr" );
    gtk_label_set_xalign ( GTK_LABEL ( ov_hdr ), 0.0f );
    ctx.ov_lbl = gtk_label_new ( "" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ctx.ov_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( ctx.ov_lbl ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( card ), ov_hdr, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), ctx.ov_lbl, FALSE, FALSE, 0 );

    ctx.mon_chk = gtk_check_button_new_with_label ( sv_tr ( STR_MODAL_AUTO_BACKUP_GAME ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( ctx.mon_chk ), g->entry.auto_monitor );
    g_signal_connect ( ctx.mon_chk, "toggled", G_CALLBACK ( on_details_mon_toggled ), &ctx );
    GtkWidget* mon_desc = gtk_label_new ( sv_tr ( STR_MODAL_AUTO_BACKUP_DESC ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( mon_desc ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( mon_desc ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( card ), ctx.mon_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), mon_desc, FALSE, FALSE, 0 );

    GtkWidget* act_row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* b_bk    = gtk_button_new_with_label ( sv_tr ( STR_LIB_BACKUP_NOW ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_bk ), "sv-primary-btn" );
    g_object_set_data_full ( G_OBJECT ( b_bk ), "game_id", g_strdup ( gid ), g_free );
    g_signal_connect ( b_bk, "clicked", G_CALLBACK ( on_backup_one_clicked ), app );

    GtkWidget* b_sync = gtk_button_new_with_label ( sv_tr ( STR_MODAL_SYNC_THIS_GAME ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_sync ), "sv-sec-btn" );
    g_signal_connect ( b_sync, "clicked", G_CALLBACK ( on_details_sync_game ), &ctx );

    gtk_box_pack_start ( GTK_BOX ( act_row ), b_bk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( act_row ), b_sync, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), act_row, FALSE, FALSE, 0 );

    GtkWidget* b_hist =
        gtk_dialog_add_button ( GTK_DIALOG ( ctx.dlg ), sv_tr ( STR_MODAL_VIEW_HISTORY ), GTK_RESPONSE_YES );
    GtkWidget* b_close =
        gtk_dialog_add_button ( GTK_DIALOG ( ctx.dlg ), sv_tr ( STR_MODAL_CLOSE ), GTK_RESPONSE_CLOSE );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_hist ), "sv-sec-btn" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_close ), "sv-primary-btn" );

    refresh_game_details_labels ( &ctx );
    gtk_widget_set_margin_bottom ( card, 10 );
    gtk_box_pack_start ( GTK_BOX ( content ), card, TRUE, TRUE, 0 );
    gtk_widget_show_all ( ctx.dlg );
    int resp = gtk_dialog_run ( GTK_DIALOG ( ctx.dlg ) );
    gtk_widget_destroy ( ctx.dlg );

    if ( resp == GTK_RESPONSE_YES )
    {
        sv_strlcpy ( app->selected_hist_gid, ctx.game_id, sizeof ( app->selected_hist_gid ) );
        reload_backups ( app );
        gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->hist_nav ), TRUE );
    }
}

static int cmp_idx_for_ui ( const void* a, const void* b )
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
    if ( w == 0 && title && title[ 0 ] && g_utf8_validate ( title, -1, nullptr ) )
    {
        char* chars = g_utf8_substring ( title, 0, MIN ( 2, g_utf8_strlen ( title, -1 ) ) );
        sv_strlcpy ( out, chars, cap );
        g_free ( chars );
        return;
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

    char mono[ 12 ] = "G";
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
        gtk_widget_set_size_request ( card, 368, 156 );

    GtkWidget* poster_w = make_poster_widget ( app, g, list_row );
    gtk_box_pack_start ( GTK_BOX ( card ), poster_w, FALSE, FALSE, 0 );

    GtkWidget* header = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* title  = gtk_label_new ( sv_game_display_name ( &g->entry ) );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_widget_set_tooltip_text ( title, sv_game_display_name ( &g->entry ) );
    gtk_label_set_ellipsize ( GTK_LABEL ( title ), PANGO_ELLIPSIZE_END );
    gtk_widget_set_hexpand ( title, TRUE );

    GtkWidget* plat = gtk_label_new ( g->entry.platform );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( plat ), "sv-pill" );
    gtk_box_pack_start ( GTK_BOX ( header ), title, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( header ), plat, FALSE, FALSE, 0 );
    if ( sv_game_has_mixed_progress ( g ) )
    {
        GtkWidget* mixed = gtk_label_new ( sv_tr ( STR_MIXED_SAVE ) );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( mixed ), "sv-pill" );
        gtk_widget_set_tooltip_text ( mixed, sv_tr ( STR_MIXED_RESTORE ) );
        gtk_box_pack_end ( GTK_BOX ( header ), mixed, FALSE, FALSE, 0 );
    }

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

    GtkWidget* b_det = gtk_button_new_with_label ( sv_tr ( STR_LIB_DETAIL_SETTINGS ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_det ), "sv-sec-btn" );
    g_object_set_data_full ( G_OBJECT ( b_det ), "game_id", g_strdup ( g->entry.id ), g_free );
    g_signal_connect ( b_det, "clicked", G_CALLBACK ( on_game_details_clicked ), app );

    gtk_box_pack_start ( GTK_BOX ( btns ), b_bk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( btns ), b_rst, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( btns ), b_exp, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( btns ), b_det, FALSE, FALSE, 0 );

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
    sv_backup_games ( &app->cfg, app->games, app->game_count, nullptr, nullptr, &ok_cnt, &created_cnt );
    char sync_error[ 256 ] = "";
    if ( created_cnt > 0 && app->cfg.auto_sync_after_backup )
    {
        int up = 0, dn = 0;
        sv_cloud_sync_all_with_db (
            &app->cfg,
            &app->db,
            &app->launcher,
            app->custom_games,
            app->custom_count,
            SV_CLOUD_NONE,
            app->cfg.sync_mode,
            nullptr,
            nullptr,
            &up,
            &dn,
            sync_error,
            sizeof ( sync_error )
        );
    }
    rescan_games ( app );
    char msg[ 128 ];
    snprintf ( msg, sizeof ( msg ), "Backup All: %d checked, %d new versions created", ok_cnt, created_cnt );
    set_status ( app, sync_error[ 0 ] ? sync_error : msg );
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
        const SvBackupVersion* ver  = &app->groups[ gi ].versions[ vi ];
        const SvDetectedGame*  live = find_detected_game_by_id ( app, ver->game_id );
        if ( live && sv_game_is_running ( live ) )
        {
            set_status ( app, "Close the game before restoring." );
            return;
        }
        char meta[ 512 ], vdisp[ 64 ];
        sv_format_version_display ( ver->version_id, vdisp, sizeof ( vdisp ) );
        snprintf (
            meta,
            sizeof ( meta ),
            "%s %s   ·   %s %s",
            sv_tr ( STR_MODAL_RESTORE_GAME_LBL ),
            app->groups[ gi ].game_title,
            sv_tr ( STR_MODAL_RESTORE_VER_LBL ),
            vdisp
        );
        if ( !run_styled_confirm_modal (
                 GTK_WINDOW ( app->window ),
                 sv_tr ( STR_MODAL_RESTORE_TITLE ),
                 meta,
                 sv_tr ( STR_MODAL_RESTORE_BODY ),
                 ver->mixed_progress ? sv_tr ( STR_MIXED_RESTORE ) : nullptr,
                 sv_tr ( STR_MODAL_CONFIRM_RESTORE_BTN ),
                 false
             ) )
        {
            return;
        }

        bool     conflict   = false;
        char     err[ 256 ] = "", msg[ 320 ];
        SvStatus st         = sv_restore_game ( &app->cfg, &app->launcher, ver, false, &conflict, err, sizeof ( err ) );
        if ( st == SV_ERR_CONFLICT && conflict )
        {
            if ( run_styled_confirm_modal (
                     GTK_WINDOW ( app->window ),
                     sv_tr ( STR_MODAL_RESTORE_CONFLICT_TITLE ),
                     meta,
                     sv_tr ( STR_MODAL_RESTORE_BODY ),
                     sv_tr ( STR_MODAL_RESTORE_NEWER_WARN ),
                     sv_tr ( STR_MODAL_CONFIRM_RESTORE_BTN ),
                     false
                 ) )
            {
                st = sv_restore_game ( &app->cfg, &app->launcher, ver, true, nullptr, err, sizeof ( err ) );
            }
            else
            {
                return;
            }
        }
        snprintf (
            msg,
            sizeof ( msg ),
            st == SV_OK ? "Restored %s (%s)" : "Restore failed: %s",
            st == SV_OK ? app->groups[ gi ].game_title : err,
            ver->version_id
        );
        if ( st == SV_OK )
            rescan_games ( app );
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
        char meta[ 512 ], vdisp[ 64 ];
        sv_format_version_display ( app->groups[ gi ].versions[ vi ].version_id, vdisp, sizeof ( vdisp ) );
        snprintf ( meta, sizeof ( meta ), "%s · %s", app->groups[ gi ].game_title, vdisp );
        if ( !run_styled_confirm_modal (
                 GTK_WINDOW ( app->window ),
                 sv_tr ( STR_MODAL_DELETE_TITLE ),
                 meta,
                 sv_tr ( STR_MODAL_DELETE_BODY ),
                 nullptr,
                 sv_tr ( STR_MODAL_DELETE_BTN ),
                 true
             ) )
        {
            return;
        }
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
                "%s  (%s)%s%s%s%s%s",
                disp,
                sz,
                v->is_permanent ? "  [PINNED]" : "",
                v->mixed_progress ? "  " : "",
                v->mixed_progress ? sv_tr ( STR_MIXED_SAVE ) : "",
                v->note[ 0 ] ? "  " : "",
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

            GtkWidget* b_ver = gtk_button_new_with_label ( sv_tr ( STR_HIST_VERIFY ) );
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
    if ( sv_export_archive ( &app->cfg, nullptr, 0, 0, false, false, out_zip, err, sizeof ( err ) ) == SV_OK )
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

static void change_schedule_type ( GtkComboBox* type, gpointer data )
{
    UiApp* app = data;
    gtk_stack_set_visible_child_name (
        GTK_STACK ( app->schedule_time ),
        gtk_combo_box_get_active ( type ) == SV_SCHED_TYPE_DAILY_AT ? "daily" : "interval"
    );
}

static void read_schedule ( UiApp* app )
{
    SvConfig*        cfg      = &app->cfg;
    bool             enabled  = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->schedule_enabled ) );
    SvScheduleType   type     = (SvScheduleType) gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->schedule_type ) );
    int              interval = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->schedule_interval ) );
    int              hour     = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->schedule_hour ) );
    int              minute   = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->schedule_minute ) );
    SvScheduleAction action   = (SvScheduleAction) gtk_combo_box_get_active ( GTK_COMBO_BOX ( app->schedule_action ) );
    if ( enabled
         && ( !cfg->scheduled_sync_enabled || type != cfg->scheduled_type || interval != cfg->scheduled_interval_min
              || hour != cfg->scheduled_hour || minute != cfg->scheduled_minute || action != cfg->scheduled_action ) )
    {
        cfg->scheduled_anchor_unix   = sv_now_unix_sec ();
        cfg->last_scheduled_run_unix = 0;
    }
    cfg->scheduled_sync_enabled = enabled;
    cfg->scheduled_action       = action;
    cfg->scheduled_type         = type;
    cfg->scheduled_interval_min = interval;
    cfg->scheduled_hour         = hour;
    cfg->scheduled_minute       = minute;
}

static const char* sync_mode_hint ( SvSyncMode mode )
{
    return sv_tr (
        mode == SV_SYNC_BIDIRECTIONAL   ? STR_CLOUD_BIDIR_NEWEST_HINT
        : mode == SV_SYNC_DOWNLOAD_ONLY ? STR_CLOUD_DOWNLOAD_HINT
                                        : STR_CLOUD_UPLOAD_HINT
    );
}

static SvStrId sync_mode_action_str ( SvSyncMode mode )
{
    if ( mode == SV_SYNC_DOWNLOAD_ONLY )
        return STR_CLOUD_DOWNLOAD_ALL;
    if ( mode == SV_SYNC_BIDIRECTIONAL )
        return STR_CLOUD_SYNC_ALL;
    return STR_CLOUD_UPLOAD_ALL;
}

static void on_cloud_mode_toggled ( GtkToggleButton* tb, gpointer user_data )
{
    if ( !gtk_toggle_button_get_active ( tb ) )
        return;
    UiApp*     app     = (UiApp*) user_data;
    SvSyncMode mode    = (SvSyncMode) GPOINTER_TO_INT ( g_object_get_data ( G_OBJECT ( tb ), "sync_mode" ) );
    app->cfg.sync_mode = mode;
    if ( app->cloud_sync_all_btn )
        gtk_button_set_label ( GTK_BUTTON ( app->cloud_sync_all_btn ), sv_tr ( sync_mode_action_str ( mode ) ) );
    if ( app->cloud_mode_hint_lbl )
    {
        gtk_label_set_text ( GTK_LABEL ( app->cloud_mode_hint_lbl ), sync_mode_hint ( mode ) );
    }
}

static void on_cloud_save_and_sync ( GtkButton* btn, gpointer user_data )
{
    UiApp* app     = (UiApp*) user_data;
    bool   do_sync = GPOINTER_TO_INT ( g_object_get_data ( G_OBJECT ( btn ), "do_sync" ) ) != 0;
    for ( int i = 0; i < 3; ++i )
    {
        if ( app->cloud_mode_btns[ i ]
             && gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->cloud_mode_btns[ i ] ) ) )
        {
            app->cfg.sync_mode = (SvSyncMode) GPOINTER_TO_INT (
                g_object_get_data ( G_OBJECT ( app->cloud_mode_btns[ i ] ), "sync_mode" )
            );
        }
    }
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
    app->cfg.rclone.enabled = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->cloud_rc_chk ) );
    sv_strlcpy (
        app->cfg.rclone.remote,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_rc_remote ) ),
        sizeof ( app->cfg.rclone.remote )
    );
    sv_strlcpy (
        app->cfg.rclone.config_path,
        gtk_entry_get_text ( GTK_ENTRY ( app->cloud_rc_cfg ) ),
        sizeof ( app->cfg.rclone.config_path )
    );
    app->cfg.redundant_cloud_backup = true;
    read_schedule ( app );
    if ( !sv_config_save ( &app->cfg, nullptr ) )
    {
        set_status ( app, sv_tr ( STR_SAVE_FAIL ) );
        return;
    }
    bool run_now   = g_object_get_data ( G_OBJECT ( btn ), "run_now" ) != nullptr;
    bool has_agent = sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    if ( !has_agent && ( app->cfg.scheduled_sync_enabled || run_now ) )
        has_agent = sv_agent_launch_if_needed ();
    if ( run_now || ( !has_agent && app->cfg.scheduled_sync_enabled && !do_sync ) )
    {
        bool sent = has_agent && sv_agent_send_cmd ( "RUN_SCHED", nullptr, 0 );
        set_status ( app, sv_tr ( sent ? STR_SCHEDULE_READY : STR_SCHEDULE_FAILED ) );
        return;
    }

    if ( do_sync )
    {
        int      up = 0, dn = 0;
        char     err[ 256 ] = "", msg[ 320 ];
        SvStatus st         = sv_cloud_sync_all_with_db (
            &app->cfg,
            &app->db,
            &app->launcher,
            app->custom_games,
            app->custom_count,
            SV_CLOUD_NONE,
            app->cfg.sync_mode,
            nullptr,
            nullptr,
            &up,
            &dn,
            err,
            sizeof ( err )
        );
        rescan_games ( app );
        if ( st == SV_OK )
            snprintf ( msg, sizeof ( msg ), sv_tr ( STR_CLOUD_DONE_F ), up, dn );
        else
            snprintf ( msg, sizeof ( msg ), "%s", err );
        gtk_label_set_text ( GTK_LABEL ( app->cloud_status_lbl ), msg );
        gtk_widget_show ( app->cloud_status_lbl );
        set_status ( app, msg );
    }
    else
    {
        set_status ( app, sv_tr ( STR_SETTINGS_SAVED ) );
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

static void on_cloud_test_rclone ( GtkButton* btn, gpointer user_data )
{
    (void) btn;
    UiApp*         app = (UiApp*) user_data;
    SvRcloneConfig rc  = app->cfg.rclone;
    sv_strlcpy ( rc.remote, gtk_entry_get_text ( GTK_ENTRY ( app->cloud_rc_remote ) ), sizeof ( rc.remote ) );
    sv_strlcpy ( rc.config_path, gtk_entry_get_text ( GTK_ENTRY ( app->cloud_rc_cfg ) ), sizeof ( rc.config_path ) );
    char msg[ 256 ] = "";
    sv_rclone_test ( &rc, msg, sizeof ( msg ) );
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
    UiApp* app = (UiApp*) user_data;
    if ( !run_styled_confirm_modal (
             GTK_WINDOW ( app->window ),
             sv_tr ( STR_MODAL_CLEAR_LOGS_TITLE ),
             nullptr,
             sv_tr ( STR_MODAL_CLEAR_LOGS_BODY ),
             nullptr,
             sv_tr ( STR_LOG_CLEAR ),
             true
         ) )
    {
        return;
    }
    sv_log_clear ();
    refresh_logs_view ( app );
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
    if ( lang_idx < 0 || lang_idx >= (int) SV_LANG_COUNT )
        lang_idx = 0;
    SvLang chosen = (SvLang) lang_idx;
    sv_strlcpy ( app->cfg.language, sv_i18n_code ( chosen ), sizeof ( app->cfg.language ) );
    sv_i18n_set_lang ( chosen );
    sv_strlcpy (
        app->cfg.backup_dir,
        gtk_entry_get_text ( GTK_ENTRY ( app->set_backup_dir ) ),
        sizeof ( app->cfg.backup_dir )
    );
    app->cfg.max_backups      = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_max_spin ) );
    app->cfg.log_max_days     = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_log_days_spin ) );
    app->cfg.log_max_total_mb = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_log_mb_spin ) );
    app->cfg.local_backup_concurrency =
        gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_conc_local_spin ) );
    app->cfg.cloud_upload_concurrency = gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_conc_up_spin ) );
    app->cfg.cloud_download_concurrency =
        gtk_spin_button_get_value_as_int ( GTK_SPIN_BUTTON ( app->set_conc_dn_spin ) );
    app->cfg.monitor_autostart      = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->set_autostart_chk ) );
    app->cfg.auto_sync_after_backup = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->set_autosync_chk ) );
    app->cfg.backup_all_accounts    = gtk_toggle_button_get_active ( GTK_TOGGLE_BUTTON ( app->set_allacct_chk ) );
    if ( !sv_config_save ( &app->cfg, nullptr ) )
    {
        set_status ( app, sv_tr ( STR_SAVE_FAIL ) );
        return;
    }
    sv_log_set_retention ( app->cfg.log_max_days, app->cfg.log_max_total_mb );
    sv_set_agent_autostart ( app->cfg.monitor_autostart, nullptr );
    sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    set_status ( app, sv_tr ( STR_SETTINGS_SAVED ) );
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

    GtkWidget* b_posters = gtk_button_new_with_label ( sv_tr ( STR_LIB_POSTERS ) );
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
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), sv_tr ( STR_LIB_ASC ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), sv_tr ( STR_LIB_DESC ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), sv_tr ( STR_LIB_UPDATED_LBL ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->lib_sort ), sv_tr ( STR_LIB_LATEST_BACKUP_LBL ) );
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
    gtk_widget_set_valign ( app->lib_flow, GTK_ALIGN_START );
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

static GtkWidget* schedule_card ( UiApp* app )
{
    GtkWidget* card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 8 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( card ), "sv-card" );
    GtkWidget* top        = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 12 );
    app->schedule_enabled = gtk_check_button_new_with_label ( sv_tr ( STR_SCHEDULE_ON ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->schedule_enabled ), app->cfg.scheduled_sync_enabled );
    gtk_box_pack_start ( GTK_BOX ( top ), app->schedule_enabled, TRUE, TRUE, 0 );
    GtkWidget* now = gtk_button_new_with_label ( sv_tr ( STR_SCHED_RUN_NOW ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( now ), "sv-sec-btn" );
    g_object_set_data ( G_OBJECT ( now ), "run_now", GINT_TO_POINTER ( 1 ) );
    g_signal_connect ( now, "clicked", G_CALLBACK ( on_cloud_save_and_sync ), app );
    gtk_box_pack_end ( GTK_BOX ( top ), now, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), top, FALSE, FALSE, 0 );
    GtkWidget* fields    = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 12 );
    app->schedule_action = gtk_combo_box_text_new ();
    static const SvStrId actions[] =
        { STR_SCHED_ACT_BACKUP_UP, STR_SCHED_ACT_UP_ONLY, STR_SCHED_ACT_BIDIR, STR_SCHED_ACT_CLOUD_DL };
    for ( size_t i = 0; i < G_N_ELEMENTS ( actions ); ++i )
        gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->schedule_action ), sv_tr ( actions[ i ] ) );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->schedule_action ), app->cfg.scheduled_action );
    gtk_box_pack_start ( GTK_BOX ( fields ), app->schedule_action, TRUE, TRUE, 0 );
    app->schedule_type = gtk_combo_box_text_new ();
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->schedule_type ), sv_tr ( STR_SCHED_BY_INTERVAL ) );
    gtk_combo_box_text_append_text ( GTK_COMBO_BOX_TEXT ( app->schedule_type ), sv_tr ( STR_SCHED_DAILY_AT ) );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->schedule_type ), app->cfg.scheduled_type );
    gtk_box_pack_start ( GTK_BOX ( fields ), app->schedule_type, FALSE, FALSE, 0 );
    app->schedule_time     = gtk_stack_new ();
    app->schedule_interval = gtk_spin_button_new_with_range ( 1, 1440, 1 );
    gtk_spin_button_set_value ( GTK_SPIN_BUTTON ( app->schedule_interval ), app->cfg.scheduled_interval_min );
    gtk_stack_add_named ( GTK_STACK ( app->schedule_time ), app->schedule_interval, "interval" );
    GtkWidget* time      = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 6 );
    app->schedule_hour   = gtk_spin_button_new_with_range ( 0, 23, 1 );
    app->schedule_minute = gtk_spin_button_new_with_range ( 0, 59, 1 );
    gtk_spin_button_set_value ( GTK_SPIN_BUTTON ( app->schedule_hour ), app->cfg.scheduled_hour );
    gtk_spin_button_set_value ( GTK_SPIN_BUTTON ( app->schedule_minute ), app->cfg.scheduled_minute );
    gtk_box_pack_start ( GTK_BOX ( time ), app->schedule_hour, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( time ), gtk_label_new ( ":" ), FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( time ), app->schedule_minute, FALSE, FALSE, 0 );
    gtk_stack_add_named ( GTK_STACK ( app->schedule_time ), time, "daily" );
    gtk_box_pack_start ( GTK_BOX ( fields ), app->schedule_time, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( card ), fields, FALSE, FALSE, 0 );
    g_signal_connect ( app->schedule_type, "changed", G_CALLBACK ( change_schedule_type ), app );
    change_schedule_type ( GTK_COMBO_BOX ( app->schedule_type ), app );
    return card;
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

    GtkWidget* seg_box = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 4 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( seg_box ), "sv-seg-box" );
    static const struct
    {
        SvSyncMode mode;
        SvStrId    lbl;
    } modes[ 3 ] = {
        { SV_SYNC_INCREMENTAL, STR_CLOUD_MODE_UPLOAD },
        { SV_SYNC_DOWNLOAD_ONLY, STR_CLOUD_MODE_DOWNLOAD },
        { SV_SYNC_BIDIRECTIONAL, STR_CLOUD_MODE_BIDIR },
    };
    GSList* grp = nullptr;
    for ( int i = 0; i < 3; ++i )
    {
        GtkWidget* rb = gtk_radio_button_new_with_label ( grp, sv_tr ( modes[ i ].lbl ) );
        grp           = gtk_radio_button_get_group ( GTK_RADIO_BUTTON ( rb ) );
        gtk_toggle_button_set_mode ( GTK_TOGGLE_BUTTON ( rb ), FALSE );
        gtk_style_context_add_class ( gtk_widget_get_style_context ( rb ), "sv-seg-btn" );
        g_object_set_data ( G_OBJECT ( rb ), "sync_mode", GINT_TO_POINTER ( (int) modes[ i ].mode ) );
        if ( app->cfg.sync_mode == modes[ i ].mode )
            gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( rb ), TRUE );
        g_signal_connect ( rb, "toggled", G_CALLBACK ( on_cloud_mode_toggled ), app );
        gtk_box_pack_start ( GTK_BOX ( seg_box ), rb, FALSE, FALSE, 0 );
        app->cloud_mode_btns[ i ] = rb;
    }

    app->cloud_sync_all_btn = gtk_button_new_with_label ( sv_tr ( sync_mode_action_str ( app->cfg.sync_mode ) ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->cloud_sync_all_btn ), "sv-primary-btn" );
    g_object_set_data ( G_OBJECT ( app->cloud_sync_all_btn ), "do_sync", GINT_TO_POINTER ( 1 ) );
    g_signal_connect ( app->cloud_sync_all_btn, "clicked", G_CALLBACK ( on_cloud_save_and_sync ), app );

    gtk_box_pack_end ( GTK_BOX ( top ), app->cloud_sync_all_btn, FALSE, FALSE, 0 );
    gtk_box_pack_end ( GTK_BOX ( top ), seg_box, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), top, FALSE, FALSE, 0 );

    app->cloud_mode_hint_lbl = gtk_label_new ( sync_mode_hint ( app->cfg.sync_mode ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->cloud_mode_hint_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->cloud_mode_hint_lbl ), 0.0f );
    gtk_label_set_line_wrap ( GTK_LABEL ( app->cloud_mode_hint_lbl ), TRUE );
    gtk_label_set_max_width_chars ( GTK_LABEL ( app->cloud_mode_hint_lbl ), 84 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), app->cloud_mode_hint_lbl, FALSE, FALSE, 0 );

    app->cloud_status_lbl = gtk_label_new ( "" );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->cloud_status_lbl ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( app->cloud_status_lbl ), 0.0f );
    gtk_label_set_ellipsize ( GTK_LABEL ( app->cloud_status_lbl ), PANGO_ELLIPSIZE_END );
    gtk_box_pack_start ( GTK_BOX ( vbox ), app->cloud_status_lbl, FALSE, FALSE, 0 );
    gtk_widget_set_no_show_all ( app->cloud_status_lbl, TRUE );

    // 1. Google Drive
    GtkWidget* gd_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( gd_card ), "sv-card" );
    char label[ 256 ];
    snprintf ( label, sizeof ( label ), "Google Drive · %s", sv_tr ( STR_CLOUD_DIR ) );
    app->cloud_gd_chk = gtk_check_button_new_with_label ( label );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_gd_chk ), app->cfg.gdrive.enabled );
    app->cloud_gd_dir = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_gd_dir ), "/home/user/GoogleDrive/GameSaver" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_gd_dir ), app->cfg.gdrive.local_sync_dir );
    gtk_box_pack_start ( GTK_BOX ( gd_card ), app->cloud_gd_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gd_card ), app->cloud_gd_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), gd_card, FALSE, FALSE, 0 );

    // 2. OneDrive
    GtkWidget* od_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( od_card ), "sv-card" );
    snprintf ( label, sizeof ( label ), "OneDrive · %s", sv_tr ( STR_CLOUD_DIR ) );
    app->cloud_od_chk = gtk_check_button_new_with_label ( label );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_od_chk ), app->cfg.onedrive.enabled );
    app->cloud_od_dir = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_od_dir ), "/home/user/OneDrive/GameSaver" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_od_dir ), app->cfg.onedrive.local_sync_dir );
    gtk_box_pack_start ( GTK_BOX ( od_card ), app->cloud_od_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( od_card ), app->cloud_od_dir, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), od_card, FALSE, FALSE, 0 );

    // 3. WebDAV
    GtkWidget* wd_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( wd_card ), "sv-card" );
    app->cloud_wd_chk = gtk_check_button_new_with_label ( "WebDAV · Nextcloud / Jianguoyun" );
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

    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_url, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_user, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), app->cloud_wd_pass, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( wd_card ), wd_btns, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), wd_card, FALSE, FALSE, 0 );

    // 4. rclone
    GtkWidget* rc_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 6 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( rc_card ), "sv-card" );
    app->cloud_rc_chk = gtk_check_button_new_with_label ( "rclone · Remote (S3 / SFTP / SMB / WebDAV)" );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->cloud_rc_chk ), app->cfg.rclone.enabled );
    app->cloud_rc_remote = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_rc_remote ), "myremote:GameSaver" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_rc_remote ), app->cfg.rclone.remote );
    app->cloud_rc_cfg = gtk_entry_new ();
    gtk_entry_set_placeholder_text ( GTK_ENTRY ( app->cloud_rc_cfg ), "Optional rclone.conf path" );
    gtk_entry_set_text ( GTK_ENTRY ( app->cloud_rc_cfg ), app->cfg.rclone.config_path );
    GtkWidget* rc_btns = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 8 );
    GtkWidget* b_rtest = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_TEST_CONN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_rtest ), "sv-sec-btn" );
    g_signal_connect ( b_rtest, "clicked", G_CALLBACK ( on_cloud_test_rclone ), app );
    gtk_box_pack_start ( GTK_BOX ( rc_btns ), b_rtest, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( rc_card ), app->cloud_rc_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( rc_card ), app->cloud_rc_remote, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( rc_card ), app->cloud_rc_cfg, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( rc_card ), rc_btns, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), rc_card, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), schedule_card ( app ), FALSE, FALSE, 0 );
    gtk_widget_set_halign ( b_save, GTK_ALIGN_START );
    gtk_box_pack_start ( GTK_BOX ( vbox ), b_save, FALSE, FALSE, 0 );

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

static GtkWidget* make_stepper_row ( const char* label_txt, int min_v, int max_v, int cur_v, GtkWidget** out_spin )
{
    GtkWidget* row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 12 );
    GtkWidget* lbl = gtk_label_new ( label_txt );
    gtk_label_set_xalign ( GTK_LABEL ( lbl ), 0.0f );
    gtk_widget_set_hexpand ( lbl, TRUE );
    GtkWidget* spin = gtk_spin_button_new_with_range ( min_v, max_v, 1 );
    gtk_spin_button_set_value ( GTK_SPIN_BUTTON ( spin ), cur_v );
    gtk_widget_set_size_request ( spin, 118, -1 );
    gtk_box_pack_start ( GTK_BOX ( row ), lbl, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( row ), spin, FALSE, FALSE, 0 );
    *out_spin = spin;
    return row;
}

typedef struct DbUpdate
{
    SvGameDb db;
    size_t   merged;
    char     path[ SV_MAX_PATH ], err[ 256 ];
} DbUpdate;

static void db_update_free ( gpointer data )
{
    DbUpdate* update = data;
    sv_gamedb_free ( &update->db );
    g_free ( update );
}

static void db_update_worker ( GTask* task, gpointer source, gpointer data, GCancellable* cancel )
{
    (void) source;
    (void) cancel;
    DbUpdate* update = data;
    bool      ok     = sv_gamedb_update_multi_source (
        &update->db,
        update->path,
        nullptr,
        &update->merged,
        update->err,
        sizeof ( update->err )
    );
    g_task_return_boolean ( task, ok );
}

static void db_update_finish ( GObject* obj, GAsyncResult* result, gpointer data )
{
    (void) obj;
    UiApp* app = data;
    if ( app != g_active_ui )
        return;
    gtk_widget_set_sensitive ( app->set_db_update, TRUE );
    DbUpdate* update = g_task_get_task_data ( G_TASK ( result ) );
    if ( !g_task_propagate_boolean ( G_TASK ( result ), nullptr ) )
    {
        set_status ( app, update->err );
        return;
    }
    sv_gamedb_free ( &app->db );
    app->db = update->db;
    sv_gamedb_init ( &update->db );
    sv_agent_send_cmd ( "RELOAD", nullptr, 0 );
    rescan_games ( app );
    char msg[ 256 ];
    snprintf ( msg, sizeof ( msg ), sv_tr ( STR_DB_DONE ), app->db.count, update->merged );
    set_status ( app, msg );
}

static void on_update_db ( GtkButton* btn, gpointer data )
{
    UiApp* app = data;
    gtk_widget_set_sensitive ( GTK_WIDGET ( btn ), FALSE );
    set_status ( app, sv_tr ( STR_DB_BUSY ) );
    DbUpdate* update = g_new0 ( DbUpdate, 1 );
    sv_strlcpy ( update->path, app->cfg.db_path, sizeof ( update->path ) );
    GTask* task = g_task_new ( nullptr, nullptr, db_update_finish, app );
    g_task_set_task_data ( task, update, db_update_free );
    g_task_run_in_thread ( task, db_update_worker );
    g_object_unref ( task );
}

static GtkWidget* build_settings_page ( UiApp* app )
{
    GtkWidget* scr   = gtk_scrolled_window_new ( nullptr, nullptr );
    GtkWidget* outer = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 0 );
    GtkWidget* vbox  = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 12 );
    gtk_widget_set_size_request ( vbox, 880, -1 );
    gtk_widget_set_halign ( vbox, GTK_ALIGN_CENTER );
    gtk_container_set_border_width ( GTK_CONTAINER ( vbox ), 18 );
    gtk_box_pack_start ( GTK_BOX ( outer ), vbox, TRUE, FALSE, 0 );
    gtk_container_add ( GTK_CONTAINER ( scr ), outer );

    GtkWidget* header = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 12 );
    GtkWidget* title  = gtk_label_new ( sv_tr ( STR_SET_TITLE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( title ), "sv-page-title" );
    gtk_label_set_xalign ( GTK_LABEL ( title ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( header ), title, FALSE, FALSE, 0 );
    app->set_db_update = gtk_button_new_with_label ( sv_tr ( STR_DB_UPDATE ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( app->set_db_update ), "sv-sec-btn" );
    g_signal_connect ( app->set_db_update, "clicked", G_CALLBACK ( on_update_db ), app );
    gtk_box_pack_end ( GTK_BOX ( header ), app->set_db_update, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), header, FALSE, FALSE, 0 );

    // Agent (gs) card
    GtkWidget* ag_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 8 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ag_card ), "sv-card" );
    GtkWidget* ag_hdr = gtk_label_new ( sv_tr ( STR_SET_AGENT_CARD ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( ag_hdr ), "sv-section-hdr" );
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

    // General & Steppers card
    GtkWidget* gen_card = gtk_box_new ( GTK_ORIENTATION_VERTICAL, 10 );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( gen_card ), "sv-card" );
    GtkWidget* gen_hdr = gtk_label_new ( sv_tr ( STR_SET_GENERAL_CARD ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( gen_hdr ), "sv-section-hdr" );
    gtk_label_set_xalign ( GTK_LABEL ( gen_hdr ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), gen_hdr, FALSE, FALSE, 0 );

    GtkWidget* l_row = gtk_box_new ( GTK_ORIENTATION_HORIZONTAL, 12 );
    GtkWidget* l_lbl = gtk_label_new ( sv_tr ( STR_SET_LANGUAGE ) );
    gtk_label_set_xalign ( GTK_LABEL ( l_lbl ), 0.0f );
    gtk_widget_set_hexpand ( l_lbl, TRUE );
    app->set_lang_combo = gtk_combo_box_text_new ();
    for ( int li = 0; li < (int) SV_LANG_COUNT; ++li )
        gtk_combo_box_text_append_text (
            GTK_COMBO_BOX_TEXT ( app->set_lang_combo ),
            sv_i18n_display_name ( (SvLang) li )
        );
    gtk_combo_box_set_active ( GTK_COMBO_BOX ( app->set_lang_combo ), (int) sv_i18n_get_lang () );
    gtk_box_pack_start ( GTK_BOX ( l_row ), l_lbl, TRUE, TRUE, 0 );
    gtk_box_pack_end ( GTK_BOX ( l_row ), app->set_lang_combo, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), l_row, FALSE, FALSE, 0 );

    GtkWidget* bd_lbl = gtk_label_new ( sv_tr ( STR_SET_BACKUP_DIR ) );
    gtk_label_set_xalign ( GTK_LABEL ( bd_lbl ), 0.0f );
    app->set_backup_dir = gtk_entry_new ();
    gtk_entry_set_text ( GTK_ENTRY ( app->set_backup_dir ), app->cfg.backup_dir );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), bd_lbl, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_backup_dir, FALSE, FALSE, 0 );

    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row ( sv_tr ( STR_SET_MAX_BACKUPS ), 1, 100, app->cfg.max_backups, &app->set_max_spin ),
        FALSE,
        FALSE,
        0
    );
    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row (
            sv_tr ( STR_SET_LOG_DAYS ),
            1,
            90,
            app->cfg.log_max_days > 0 ? app->cfg.log_max_days : 7,
            &app->set_log_days_spin
        ),
        FALSE,
        FALSE,
        0
    );
    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row (
            sv_tr ( STR_SET_LOG_MB ),
            1,
            100,
            app->cfg.log_max_total_mb > 0 ? app->cfg.log_max_total_mb : 10,
            &app->set_log_mb_spin
        ),
        FALSE,
        FALSE,
        0
    );
    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row (
            sv_tr ( STR_SET_LOCAL_JOBS ),
            1,
            32,
            app->cfg.local_backup_concurrency > 0 ? app->cfg.local_backup_concurrency : 4,
            &app->set_conc_local_spin
        ),
        FALSE,
        FALSE,
        0
    );
    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row (
            sv_tr ( STR_SET_UPLOAD_JOBS ),
            1,
            32,
            app->cfg.cloud_upload_concurrency > 0 ? app->cfg.cloud_upload_concurrency : 3,
            &app->set_conc_up_spin
        ),
        FALSE,
        FALSE,
        0
    );
    gtk_box_pack_start (
        GTK_BOX ( gen_card ),
        make_stepper_row (
            sv_tr ( STR_SET_DOWNLOAD_JOBS ),
            1,
            32,
            app->cfg.cloud_download_concurrency > 0 ? app->cfg.cloud_download_concurrency : 3,
            &app->set_conc_dn_spin
        ),
        FALSE,
        FALSE,
        0
    );

    app->set_autostart_chk = gtk_check_button_new_with_label ( sv_tr ( STR_SET_AUTOSTART ) );
    gtk_toggle_button_set_active (
        GTK_TOGGLE_BUTTON ( app->set_autostart_chk ),
        app->cfg.monitor_autostart || sv_is_agent_autostart_enabled ()
    );
    app->set_autosync_chk = gtk_check_button_new_with_label ( sv_tr ( STR_SET_AUTO_SYNC ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->set_autosync_chk ), app->cfg.auto_sync_after_backup );
    app->set_allacct_chk = gtk_check_button_new_with_label ( sv_tr ( STR_SET_ALL_ACCOUNTS ) );
    gtk_toggle_button_set_active ( GTK_TOGGLE_BUTTON ( app->set_allacct_chk ), app->cfg.backup_all_accounts );

    GtkWidget* b_save = gtk_button_new_with_label ( sv_tr ( STR_CLOUD_SAVE_BTN ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( b_save ), "sv-primary-btn" );
    gtk_widget_set_halign ( b_save, GTK_ALIGN_START );
    g_signal_connect ( b_save, "clicked", G_CALLBACK ( on_settings_save ), app );

    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_autostart_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_autosync_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), app->set_allacct_chk, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( gen_card ), b_save, FALSE, FALSE, 0 );
    gtk_box_pack_start ( GTK_BOX ( vbox ), gen_card, FALSE, FALSE, 0 );

    GtkWidget* about = gtk_label_new ( sv_tr ( STR_SET_ABOUT_CARD ) );
    gtk_style_context_add_class ( gtk_widget_get_style_context ( about ), "sv-muted" );
    gtk_label_set_xalign ( GTK_LABEL ( about ), 0.0f );
    gtk_box_pack_start ( GTK_BOX ( vbox ), about, FALSE, FALSE, 0 );
    return scr;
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
        if ( !strcmp ( tabs[ i ].name, "history" ) )
            app->hist_nav = rb;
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
    sv_strlist_free ( &app->cfg.install_override_ids );
    sv_strlist_free ( &app->cfg.install_override_paths );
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
