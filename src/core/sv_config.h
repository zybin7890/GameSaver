#pragma once

#include "sv_types.h"

void sv_config_defaults ( SvConfig* cfg );
bool sv_config_load ( SvConfig* cfg, const char* path_override );
bool sv_config_load_strict ( SvConfig* cfg, const char* path_override );
bool sv_config_save ( const SvConfig* cfg, const char* path_override );
bool sv_config_export ( const SvConfig* cfg, const char* out_json_path, bool include_secrets );
bool sv_config_import ( SvConfig* cfg, const char* in_json_path );

bool sv_custom_games_load ( const char* path_override, SvGameEntry** out_games, size_t* out_count );
bool sv_custom_games_save ( const char* path_override, const SvGameEntry* games, size_t count );
void sv_game_entry_free ( SvGameEntry* entry );
void sv_game_entries_free ( SvGameEntry* entries, size_t count );

bool sv_monitor_prefs_load ( const char* path_override, SvStrList* out_enabled_ids, SvStrList* out_disabled_ids );
bool sv_monitor_prefs_save ( const char* path_override, const SvStrList* enabled_ids, const SvStrList* disabled_ids );

bool sv_set_agent_autostart ( bool enable, const char* agent_exe_path );
bool sv_is_agent_autostart_enabled ( void );
bool sv_config_set_install_override ( SvConfig* cfg, const char* game_id, const char* install_dir );
bool sv_config_clear_install_override ( SvConfig* cfg, const char* game_id );
