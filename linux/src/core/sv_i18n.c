#include "sv_i18n.h"

static SvLang s_lang = SV_LANG_ZH_CN;

void sv_i18n_set_lang ( SvLang lang )
{
    if ( lang >= 0 && lang < SV_LANG_COUNT )
        s_lang = lang;
}

SvLang sv_i18n_get_lang ( void )
{
    return s_lang;
}

SvLang sv_i18n_from_code ( const char* code )
{
    if ( !code || !code[ 0 ] )
        return SV_LANG_ZH_CN;
    if ( sv_strncasecmp ( code, "en", 2 ) == 0 )
        return SV_LANG_EN;
    return SV_LANG_ZH_CN;
}

const char* sv_i18n_code ( SvLang lang )
{
    static const char* const codes[ SV_LANG_COUNT ] = { "zh_CN", "en_US" };
    return ( lang >= 0 && lang < SV_LANG_COUNT ) ? codes[ lang ] : "zh_CN";
}

const char* sv_i18n_display_name ( SvLang lang )
{
    static const char* const names[ SV_LANG_COUNT ] = { "简体中文", "English" };
    return ( lang >= 0 && lang < SV_LANG_COUNT ) ? names[ lang ] : "简体中文";
}

static const char* const k_strings[ STR_COUNT ][ SV_LANG_COUNT ] = {
    [STR_APP_SUBTITLE] = { "游戏存档云端管家", "Game Save Cloud Manager" },
    [STR_NAV_LIBRARY]  = { "游戏库", "Library" },
    [STR_NAV_HISTORY]  = { "版本与还原", "History" },
    [STR_NAV_CUSTOM]   = { "自定义游戏", "Custom Games" },
    [STR_NAV_CLOUD]    = { "云同步", "Cloud Sync" },
    [STR_NAV_LOGS]     = { "日志", "Logs" },
    [STR_NAV_SETTINGS] = { "设置", "Settings" },

    [STR_AGENT_RUNNING]     = { "后台守护中", "Agent running" },
    [STR_AGENT_PAUSED]      = { "后台守护已暂停", "Agent paused" },
    [STR_AGENT_STOPPED]     = { "后台服务未启动", "Agent stopped" },
    [STR_AGENT_CLICK_SETUP] = { "前往设置管理", "Manage in Settings" },
    [STR_UNIT_GAMES]        = { "款游戏", "games" },
    [STR_BADGE_ACTIVE]      = { "运行中", "active" },
    [STR_BADGE_RUNNING]     = { "运行中", "Running" },

    [STR_LIB_TITLE]             = { "游戏库", "Game Library" },
    [STR_LIB_SEARCH_HINT]       = { "搜索游戏名称...", "Search games..." },
    [STR_LIB_RESCAN]            = { "重新扫描", "Rescan" },
    [STR_LIB_OPEN_BACKUP_DIR]   = { "打开备份目录", "Backup Folder" },
    [STR_LIB_BACKUP_ALL]        = { "全部备份", "Back Up All" },
    [STR_LIB_VIEW_LABEL]        = { "视图:", "View:" },
    [STR_LIB_VIEW_GRID]         = { "海报网格", "Grid" },
    [STR_LIB_VIEW_LIST]         = { "列表视图", "List" },
    [STR_LIB_SORT_LABEL]        = { "排序:", "Sort:" },
    [STR_LIB_PLATFORM_LABEL]    = { "平台:", "Platform:" },
    [STR_LIB_ALL_PLATFORMS]     = { "全部平台", "All Platforms" },
    [STR_LIB_INSTALLED_ONLY]    = { "仅已安装", "Installed Only" },
    [STR_LIB_BACKUP_NOW]        = { "立即备份", "Back Up" },
    [STR_LIB_EXPORT]            = { "导出", "Export" },
    [STR_LIB_RESTORE]           = { "还原", "Restore" },
    [STR_LIB_NO_GAMES]          = { "未检测到匹配的游戏存档", "No matching game saves found" },
    [STR_LIB_SAVE_LBL]          = { "存档", "Save" },
    [STR_LIB_UPDATED_LBL]       = { "更新于", "Updated" },
    [STR_LIB_LATEST_BACKUP_LBL] = { "最新备份", "Latest backup" },
    [STR_LIB_NONE]              = { "暂无", "None" },

    [STR_HIST_TITLE]        = { "版本与还原", "Backups & Restore" },
    [STR_HIST_EXPORT_ALL]   = { "导出全部", "Export All" },
    [STR_HIST_UPLOAD_CLOUD] = { "上传到云", "Upload to Cloud" },
    [STR_HIST_RESTORE_BTN]  = { "还原此版本", "Restore" },
    [STR_HIST_PIN]          = { "固定", "Pin" },
    [STR_HIST_UNPIN]        = { "取消固定", "Unpin" },
    [STR_HIST_OPEN_DIR]     = { "打开目录", "Open Folder" },
    [STR_HIST_EXPORT_ZIP]   = { "导出 ZIP", "Export ZIP" },
    [STR_HIST_DELETE]       = { "删除", "Delete" },
    [STR_HIST_EMPTY]        = { "暂无本地备份记录", "No local backups yet" },
    [STR_HIST_SELECT_GAME]  = { "请在左侧选择一款游戏", "Select a game on the left" },

    [STR_CUST_TITLE]          = { "自定义游戏", "Custom Games" },
    [STR_CUST_EXPORT_CARD]    = { "数据导出与导入 (.zip / .svb)", "Export & Import (.zip / .svb)" },
    [STR_CUST_INC_CONFIG]     = { "包含应用配置 config.json", "Include config.json" },
    [STR_CUST_EXPORT_ALL_BTN] = { "导出备份包", "Export Archive" },
    [STR_CUST_IMPORT_BTN]     = { "导入备份包", "Import Archive" },
    [STR_CUST_ADD_CARD]       = { "添加自定义游戏存档规则", "Add Custom Game Rule" },
    [STR_CUST_GAME_NAME]      = { "游戏名称", "Game Title" },
    [STR_CUST_PROC_NAME]      = { "进程名 (Linux/Proton 可执行文件名)", "Process Name (executable)" },
    [STR_CUST_SAVE_PATH]      = { "存档文件或目录路径", "Save File or Directory Path" },
    [STR_CUST_BROWSE_DIR]     = { "选文件夹", "Folder" },
    [STR_CUST_BROWSE_FILE]    = { "选文件", "File" },
    [STR_CUST_SAVE_BTN]       = { "保存自定义游戏", "Save Rule" },
    [STR_CUST_LIST_TITLE]     = { "已添加的自定义游戏", "Saved Custom Games" },
    [STR_CUST_EMPTY_HINT]     = { "还没有自定义游戏规则。", "No custom game rules yet." },

    [STR_CLOUD_TITLE]         = { "云同步", "Cloud Sync" },
    [STR_CLOUD_MODE_UPLOAD]   = { "仅上传", "Upload Only" },
    [STR_CLOUD_MODE_BIDIR]    = { "双向同步", "Two-way Sync" },
    [STR_CLOUD_UPLOAD_ALL]    = { "立即上传", "Upload Now" },
    [STR_CLOUD_SYNC_ALL]      = { "立即同步", "Sync Now" },
    [STR_CLOUD_HERO_ALL_OK]   = { "云同步就绪", "Cloud Ready" },
    [STR_CLOUD_HERO_DISABLED] = { "尚未启用云端存储", "No Cloud Provider Enabled" },
    [STR_CLOUD_HERO_SUB] =
        { "原子写入 (.uploading_*.tmp -> fsync -> SHA-256 -> rename) · Google Drive -> OneDrive -> WebDAV",
            "Atomic sync (.uploading_*.tmp -> fsync -> SHA-256 -> rename) · Google Drive -> OneDrive -> WebDAV" },
    [STR_CLOUD_PROVIDERS_HEADING] = { "存储位置 (按优先顺序)", "Storage Providers (Ordered)" },
    [STR_CLOUD_STATUS_LOCAL_APP]  = { "本地同步 / 挂载目录", "Local / Mounted Folder" },
    [STR_CLOUD_STATUS_CONFIGURED] = { "已配置", "Configured" },
    [STR_CLOUD_STATUS_DISABLED]   = { "已停用", "Disabled" },
    [STR_CLOUD_STATUS_NOT_SETUP]  = { "未设置", "Not Set Up" },
    [STR_CLOUD_OPEN_FOLDER]       = { "打开同步目录", "Open Folder" },
    [STR_CLOUD_BIND_LOCAL]        = { "选择同步目录", "Select Folder" },
    [STR_CLOUD_TEST_CONN]         = { "测试连接", "Test" },
    [STR_CLOUD_UPLOAD_NOW]        = { "立即上传", "Upload" },
    [STR_CLOUD_SYNC_NOW]          = { "立即同步", "Sync" },
    [STR_CLOUD_SAVE_BTN]          = { "保存配置", "Save" },
    [STR_CLOUD_WD_URL_LBL]        = { "服务器地址 (URL)", "Server URL" },
    [STR_CLOUD_WD_USER_LBL]       = { "用户名", "Username" },
    [STR_CLOUD_WD_PASS_LBL]       = { "密码 / 应用专用密码", "Password" },

    [STR_LOG_TITLE]       = { "运行日志 (~/GameSaver/logs)", "Activity Logs (~/GameSaver/logs)" },
    [STR_LOG_FILTER_ALL]  = { "全部日志", "All" },
    [STR_LOG_FILTER_INFO] = { "仅信息", "Info" },
    [STR_LOG_FILTER_WARN] = { "仅警告", "Warnings" },
    [STR_LOG_FILTER_ERR]  = { "仅错误", "Errors" },
    [STR_LOG_REFRESH]     = { "刷新", "Refresh" },
    [STR_LOG_CLEAR]       = { "清空日志", "Clear" },
    [STR_LOG_EMPTY]       = { "暂无运行日志。", "No activity logs yet." },

    [STR_SET_TITLE]        = { "设置", "Settings" },
    [STR_SET_AGENT_CARD]   = { "后台守护服务 (gamesaver-agent)", "Background Agent (gamesaver-agent)" },
    [STR_SET_AGENT_STOP]   = { "停止后台服务", "Stop Agent" },
    [STR_SET_AGENT_START]  = { "启动后台服务", "Start Agent" },
    [STR_SET_AGENT_PAUSE]  = { "暂停监控", "Pause" },
    [STR_SET_AGENT_RESUME] = { "恢复监控", "Resume" },
    [STR_SET_GENERAL_CARD] = { "常规与备份策略", "General & Backup" },
    [STR_SET_LANGUAGE]     = { "界面语言:", "Language:" },
    [STR_SET_BACKUP_DIR]   = { "本地备份存储目录", "Local Backup Directory" },
    [STR_SET_AUTO_SYNC]    = { "备份变化后自动上传云端", "Auto-upload after backup" },
    [STR_SET_ALL_ACCOUNTS] = { "备份同一游戏的所有账号存档", "Back up all Steam accounts" },
    [STR_SET_MAX_BACKUPS]  = { "每款游戏保留版本数 (不含固定):", "Max unpinned versions per game:" },
    [STR_SET_ABOUT_CARD]   = { "关于 GameSaver Linux v" SV_APP_VERSION, "About GameSaver Linux v" SV_APP_VERSION },
};

const char* sv_tr ( SvStrId id )
{
    if ( id < 0 || id >= STR_COUNT )
        return "";
    const char* s = k_strings[ id ][ s_lang ];
    if ( s && s[ 0 ] )
        return s;
    const char* en = k_strings[ id ][ SV_LANG_EN ];
    return en ? en : "";
}
