#include "sv_i18n.h"

#include <string.h>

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
    if ( sv_strncasecmp ( code, "ja", 2 ) == 0 || sv_strncasecmp ( code, "jp", 2 ) == 0 )
        return SV_LANG_JA;
    if ( sv_strncasecmp ( code, "ko", 2 ) == 0 || sv_strncasecmp ( code, "kr", 2 ) == 0 )
        return SV_LANG_KO;
    if ( sv_strncasecmp ( code, "es", 2 ) == 0 )
        return SV_LANG_ES;
    if ( sv_strncasecmp ( code, "ru", 2 ) == 0 )
        return SV_LANG_RU;
    return SV_LANG_ZH_CN;
}

const char* sv_i18n_code ( SvLang lang )
{
    static const char* const codes[ SV_LANG_COUNT ] = { "zh_CN", "en_US", "ja_JP", "ko_KR", "es_ES", "ru_RU" };
    return ( lang >= 0 && lang < SV_LANG_COUNT ) ? codes[ lang ] : "zh_CN";
}

const char* sv_i18n_display_name ( SvLang lang )
{
    static const char* const names[ SV_LANG_COUNT ] =
        { "简体中文", "English", "日本語", "한국어", "Español", "Русский" };
    return ( lang >= 0 && lang < SV_LANG_COUNT ) ? names[ lang ] : "简体中文";
}

const wchar_t* sv_i18n_locale_w ( SvLang lang )
{
    static const wchar_t* const locales[ SV_LANG_COUNT ] =
        { L"zh-CN", L"en-US", L"ja-JP", L"ko-KR", L"es-ES", L"ru-RU" };
    return ( lang >= 0 && lang < SV_LANG_COUNT ) ? locales[ lang ] : L"zh-CN";
}

static const char* const k_strings[ STR_COUNT ][ SV_LANG_COUNT ] = {
    [STR_APP_SUBTITLE] =
        {
            "游戏存档云端管家",
            "Game Save Cloud Manager",
            "ゲームセーブ管理",
            "게임 세이브 클라우드",
            "Gestor de partidas en la nube",
            "Облачный менеджер сохранений",
        },

    // Navigation (Claude Opus 5.5 High unified 6-tab IA)
    [STR_NAV_LIBRARY] = { "游戏库", "Library", "ライブラリ", "라이브러리", "Biblioteca", "Библиотека" },
    [STR_NAV_HISTORY] = { "版本与还原", "History", "履歴と復元", "기록 및 복원", "Historial", "История" },
    [STR_NAV_CUSTOM] = { "自定义游戏", "Custom games", "カスタムゲーム", "사용자 지정", "Juegos propios", "Свои игры" },
    [STR_NAV_CLOUD]  = { "云同步", "Cloud", "クラウド", "클라우드", "Nube", "Облако" },
    [STR_NAV_LOGS]   = { "日志", "Logs", "ログ", "로그", "Registro", "Журнал" },
    [STR_NAV_SETTINGS] = { "设置", "Settings", "設定", "설정", "Ajustes", "Настройки" },

    // Sidebar agent card
    [STR_AGENT_RUNNING] =
        { "后台守护中",
            "Running in background",
            "バックグラウンド実行中",
            "백그라운드 실행 중",
            "En segundo plano",
            "Работает в фоне" },
    [STR_AGENT_PAUSED] =
        { "后台守护已暂停",
            "Background paused",
            "バックグラウンド一時停止",
            "백그라운드 일시정지",
            "En pausa",
            "На паузе" },
    [STR_AGENT_STOPPED] =
        { "后台服务未启动",
            "Background stopped",
            "バックグラウンド停止中",
            "백그라운드 중지됨",
            "Servicio detenido",
            "Служба остановлена" },
    [STR_AGENT_CLICK_SETUP] =
        { "点击前往设置",
            "Click to configure",
            "クリックして設定",
            "클릭하여 설정",
            "Clic para configurar",
            "Нажмите для настройки" },
    [STR_UNIT_GAMES]   = { "款游戏", "games", "本", "개 게임", "juegos", "игр" },
    [STR_BADGE_ACTIVE] = { "运行中任务", "active", "実行中", "실행 중", "activas", "активно" },
    [STR_MIXED_SAVE]   = { "混合档", "Mixed", "混合データ", "혼합 저장", "Mixta", "Смешанный" },
    [STR_MIXED_BACKUP] =
        { "混合档有变化就整份备份。只允许手动还原。",
            "Mixed saves are backed up in full. Restore manually.",
            "混合データは丸ごと保存し、復元は手動で行います。",
            "혼합 저장은 전체 백업되고 수동으로만 복원됩니다.",
            "Copia mixta completa. Solo se restaura a mano.",
            "Смешанный файл сохраняется целиком. Возврат вручную." },
    [STR_MIXED_RESTORE] =
        { "混合档含有进度，也可能含有设置。还原前会保留本机快照，随后整份替换。",
            "This mixed save may include settings. A local snapshot is kept before replacing the entire save.",
            "混合データには設定が含まれる場合があります。復元前に現在のデータを保存します。",
            "혼합 저장 파일에 설정이 포함될 수 있습니다. 전체 복원 전에 로컬 사본을 만듭니다.",
            "Puede incluir ajustes. Se guardará una copia local antes de restaurar el archivo completo.",
            "Могут измениться и настройки. Сначала будет создана локальная копия." },
    [STR_BADGE_RUNNING] = { "运行中", "Running", "実行中", "실행 중", "En curso", "Запущена" },

    // Tab 0: Library
    [STR_LIB_TITLE] =
        { "游戏库", "Game Library", "ゲームライブラリ", "게임 라이브러리", "Biblioteca de juegos", "Библиотека игр" },
    [STR_LIB_SEARCH_HINT] =
        { "搜索游戏名称...", "Search games...", "ゲームを検索...", "게임 검색...", "Buscar juegos...", "Поиск игр..." },
    [STR_LIB_RESCAN]    = { "重新扫描", "Rescan", "再スキャン", "다시 검색", "Reescanear", "Сканировать" },
    [STR_LIB_UPDATE_DB] = { "更新游戏库", "Update DB", "DB更新", "DB 업데이트", "Actualizar BD", "Обновить базу" },
    [STR_LIB_OPEN_BACKUP_DIR] =
        { "打开备份目录", "Backup folder", "保存先を開く", "백업 폴더", "Abrir carpeta", "Папка копий" },
    [STR_LIB_BACKUP_ALL] =
        { "全部备份", "Back up all", "すべてバックアップ", "모두 백업", "Copiar todo", "Копии всех" },
    [STR_LIB_VIEW_LABEL]     = { "视图:", "View:", "表示:", "보기:", "Vista:", "Вид:" },
    [STR_LIB_VIEW_GRID]      = { "海报视图", "Poster Grid", "ポスター表示", "포스터 보기", "Cuadrícula", "Сетка" },
    [STR_LIB_VIEW_LIST]      = { "列表视图", "List View", "リスト表示", "목록 보기", "Lista", "Список" },
    [STR_LIB_SORT_LABEL]     = { "排序:", "Sort:", "並び替え:", "정렬:", "Orden:", "Сортировка:" },
    [STR_LIB_PLATFORM_LABEL] = { "平台:", "Platform:", "プラットフォーム:", "플랫폼:", "Plataforma:", "Платформа:" },
    [STR_LIB_ALL_PLATFORMS]  = { "全部平台", "All platforms", "すべて", "모든 플랫폼", "Todas", "Все платформы" },
    [STR_LIB_INSTALLED_ONLY] =
        { "仅已安装", "Installed only", "インストール済のみ", "설치됨만", "Solo instalados", "Только установл." },
    [STR_LIB_BACKUP_NOW] = { "立即备份", "Back up", "バックアップ", "백업", "Hacer copia", "Копия" },
    [STR_LIB_EXPORT]     = { "导出", "Export", "書出", "내보내기", "Exportar", "Экспорт" },
    [STR_LIB_RESTORE]    = { "还原", "Restore", "復元", "복원", "Restaurar", "Восст." },
    [STR_LIB_NO_GAMES] =
        { "未检测到匹配的游戏存档",
            "No matching save data found",
            "該当するセーブデータがありません",
            "일치하는 세이브가 없습니다",
            "No se encontraron partidas",
            "Сохранения не найдены" },
    [STR_LIB_SCANNING] =
        { "正在扫描本机游戏存档，请稍候...",
            "Scanning local game saves, please wait...",
            "セーブデータをスキャン中です...",
            "로컬 게임 세이브를 검색하는 중...",
            "Escaneando partidas locales...",
            "Сканирование локальных сохранений..." },
    [STR_LIB_SAVE_LBL]    = { "存档", "Save", "セーブ", "세이브", "Partida", "Сохранение" },
    [STR_LIB_UPDATED_LBL] = { "更新于", "Updated", "更新", "수정", "Actualizado", "Обновлено" },
    [STR_LIB_LATEST_BACKUP_LBL] =
        { "最新备份", "Latest backup", "最新バックアップ", "최근 백업", "Última copia", "Посл. копия" },
    [STR_LIB_BACKUP_SHORT] = { "备份", "Backup", "バックアップ", "백업", "Copia", "Копия" },
    [STR_LIB_NONE]         = { "暂无", "None", "なし", "없음", "Ninguna", "Нет" },

    // Tab 1: History & Restore
    [STR_HIST_TITLE] =
        { "版本与还原",
            "History & Restore",
            "履歴と復元",
            "기록 및 복원",
            "Historial y restauración",
            "История и восстановление" },
    [STR_HIST_EXPORT_ALL] =
        { "导出全部版本", "Export all", "全バージョン書出", "전체 내보내기", "Exportar todo", "Экспорт всех" },
    [STR_HIST_UPLOAD_CLOUD] =
        { "上传到云", "Upload to cloud", "クラウドへ送信", "클라우드 업로드", "Subir a la nube", "Отправить в облако" },
    [STR_HIST_RESTORE_BTN] = { "还原", "Restore", "復元", "복원", "Restaurar", "Восстановить" },
    [STR_HIST_PIN]         = { "固定", "Pin", "固定", "고정", "Fijar", "Закрепить" },
    [STR_HIST_UNPIN]       = { "取消固定", "Unpin", "固定解除", "고정 해제", "Desfijar", "Открепить" },
    [STR_HIST_OPEN_DIR]    = { "打开位置", "Open folder", "フォルダを開く", "폴더 열기", "Abrir", "Папка" },
    [STR_HIST_EXPORT_ZIP]  = { "导出", "Export", "書出", "내보내기", "Exportar", "Экспорт" },
    [STR_HIST_DELETE]      = { "删除", "Delete", "削除", "삭제", "Eliminar", "Удалить" },
    [STR_HIST_EMPTY] =
        { "暂无本地备份记录",
            "No local backups yet",
            "バックアップ履歴がありません",
            "백업 기록이 없습니다",
            "Aún no hay copias",
            "Резервных копий нет" },
    [STR_HIST_SELECT_GAME] =
        { "请在左侧选择一款游戏",
            "Select a game on the left",
            "左側からゲームを選択してください",
            "왼쪽에서 게임을 선택하세요",
            "Selecciona un juego a la izquierda",
            "Выберите игру слева" },

    // Tab 2: Custom Games
    [STR_CUST_TITLE] =
        { "自定义游戏", "Custom Games", "カスタムゲーム", "사용자 지정 게임", "Juegos propios", "Свои игры" },
    [STR_CUST_EXPORT_CARD] =
        { "数据导出与导入 (.zip)",
            "Export & Import (.zip)",
            "データのエクスポート / インポート",
            "내보내기 및 가져오기",
            "Exportar e importar (.zip)",
            "Экспорт и импорт (.zip)" },
    [STR_CUST_INC_CONFIG] =
        { "包含应用配置 config.json",
            "Include app config.json",
            "アプリ設定を含める",
            "앱 설정 포함",
            "Incluir config.json",
            "Включить config.json" },
    [STR_CUST_EXPORT_ALL_BTN] =
        { "导出备份包 (.zip)",
            "Export archive (.zip)",
            "バックアップを書き出す",
            "백업 내보내기 (.zip)",
            "Exportar copia (.zip)",
            "Экспорт архива (.zip)" },
    [STR_CUST_IMPORT_BTN] =
        { "导入备份包 (.zip)",
            "Import archive (.zip)",
            "バックアップを読み込む",
            "백업 가져오기 (.zip)",
            "Importar copia (.zip)",
            "Импорт архива (.zip)" },
    [STR_CUST_ADD_CARD] =
        { "添加自定义游戏存档规则",
            "Add Custom Game Rule",
            "カスタムゲーム規則を追加",
            "사용자 지정 게임 규칙 추가",
            "Añadir regla de juego",
            "Добавить правило игры" },
    [STR_CUST_GAME_NAME] = { "游戏名称", "Game title", "ゲーム名", "게임 이름", "Nombre del juego", "Название игры" },
    [STR_CUST_PROC_NAME] =
        { "进程名 (.exe，用于后台自动识别)",
            "Process (.exe for auto-backup)",
            "プロセス名 (.exe)",
            "프로세스 (.exe)",
            "Proceso (.exe)",
            "Процесс (.exe)" },
    [STR_CUST_SAVE_PATH] =
        { "存档文件或目录路径",
            "Save file or folder path",
            "セーブデータのパス",
            "세이브 파일/폴더 경로",
            "Ruta de la partida",
            "Путь к сохранениям" },
    [STR_CUST_BROWSE_DIR]  = { "选文件夹", "Folder", "フォルダ", "폴더", "Carpeta", "Папка" },
    [STR_CUST_BROWSE_FILE] = { "选文件", "File", "ファイル", "파일", "Archivo", "Файл" },
    [STR_CUST_POSTER_PATH] =
        { "游戏海报图片路径 (可选)",
            "Poster image path (optional)",
            "ポスター画像 (任意)",
            "포스터 이미지 (선택)",
            "Imagen de portada (opcional)",
            "Обложка (необязательно)" },
    [STR_CUST_BROWSE_POSTER] = { "选择图片...", "Browse...", "選択...", "찾아보기...", "Explorar...", "Обзор..." },
    [STR_CUST_REG_PATH] =
        { "注册表存档键 (可选)",
            "Registry key (optional)",
            "レジストリキー (任意)",
            "레지스트리 키 (선택)",
            "Clave de registro (opcional)",
            "Ключ реестра (необяз.)" },
    [STR_CUST_SAVE_BTN] = { "保存自定义游戏", "Save rule", "保存", "저장", "Guardar", "Сохранить" },
    [STR_CUST_LIST_TITLE] =
        { "已添加的自定义游戏",
            "Saved Custom Games",
            "登録済みカスタムゲーム",
            "등록된 사용자 지정 게임",
            "Juegos propios guardados",
            "Сохранённые игры" },
    [STR_CUST_EMPTY_HINT] =
        { "还没有自定义游戏。添加一个不在库里的游戏，Game Saver 会在它退出后自动备份。",
            "No custom games yet. Add any game not in the database for automatic backup on exit.",
            "カスタムゲームはまだありません。追加すると終了時に自動バックアップされます。",
            "등록된 게임이 없습니다. 게임을 추가하면 종료 시 자동 백업됩니다.",
            "Aún no hay juegos propios. Añade uno para hacer copias automáticas al salir.",
            "Своих игр пока нет. Добавьте игру для автокопирования при выходе." },

    // Tab 3: Cloud Sync
    [STR_CLOUD_TITLE] =
        { "云同步",
            "Cloud Sync",
            "クラウド同期",
            "클라우드 동기화",
            "Sincronización en la nube",
            "Облачная синхронизация" },
    [STR_CLOUD_MODE_UPLOAD] =
        { "仅上传", "Upload only", "アップロードのみ", "업로드만", "Solo subir", "Только отправка" },
    [STR_CLOUD_MODE_BIDIR] =
        { "双向同步", "Two-way sync", "双方向同期", "양방향 동기화", "Bidireccional", "Двусторонняя" },
    [STR_CLOUD_UPLOAD_ALL] =
        { "立即上传", "Upload now", "今すぐアップロード", "지금 업로드", "Subir ahora", "Отправить сейчас" },
    [STR_CLOUD_SYNC_ALL] = { "立即同步", "Sync now", "今すぐ同期", "지금 동기화", "Sincronizar", "Синхронизировать" },
    [STR_CLOUD_HERO_ALL_OK] =
        { "云同步就绪", "Cloud Ready", "クラウド準備完了", "클라우드 준비됨", "Nube lista", "Облако готово" },
    [STR_CLOUD_HERO_DISABLED] =
        { "尚未启用云端存储",
            "No Cloud Provider Enabled",
            "クラウド未設定",
            "클라우드 미사용",
            "Sin nube activa",
            "Облако не включено" },
    [STR_CLOUD_HERO_SUB] =
        { "将本地备份上传到已启用的云盘，跳过已有版本。",
            "Uploads missing versions from your backup library to the selected cloud drives.",
            "ローカルのバックアップから未送信のバージョンをアップロードします。",
            "선택한 클라우드에 없는 로컬 백업을 업로드합니다.",
            "Sube las copias locales que falten en la nube.",
            "Загружает недостающие локальные копии в облако." },
    [STR_CLOUD_AUTO_UPLOAD] = { "自动上传", "Auto upload", "自動送信", "자동 업로드", "Subida auto", "Автоотправка" },
    [STR_CLOUD_PROVIDERS_HEADING] =
        { "存储位置", "Storage Providers", "保存先", "저장 위치", "Proveedores", "Хранилища" },
    [STR_CLOUD_STATUS_LOCAL_APP] =
        { "桌面客户端", "Desktop app", "デスクトップアプリ", "데스크톱 앱", "App de escritorio", "Приложение ПК" },
    [STR_CLOUD_STATUS_OAUTH_OK] =
        { "OAuth 已授权", "OAuth connected", "OAuth 連携済み", "OAuth 연결됨", "OAuth conectado", "OAuth подключён" },
    [STR_CLOUD_STATUS_CONFIGURED] = { "已配置", "Configured", "設定済み", "설정됨", "Configurado", "Настроено" },
    [STR_CLOUD_STATUS_DISABLED]   = { "已停用", "Disabled", "無効", "비활성", "Desactivado", "Отключено" },
    [STR_CLOUD_STATUS_NOT_SETUP]  = { "未设置", "Not set up", "未設定", "미설정", "Sin configurar", "Не настроено" },
    [STR_CLOUD_OPEN_FOLDER] =
        { "打开同步文件夹", "Open folder", "フォルダを開く", "폴더 열기", "Abrir carpeta", "Открыть папку" },
    [STR_CLOUD_CHANGE_DIR] =
        { "更改目录", "Change folder", "フォルダ変更", "폴더 변경", "Cambiar carpeta", "Сменить папку" },
    [STR_CLOUD_BIND_LOCAL] =
        { "绑定本地目录", "Use local folder", "ローカル連携", "로컬 폴더 연결", "Carpeta local", "Локальная папка" },
    [STR_CLOUD_RECONNECT] = { "重新连接", "Reconnect", "再接続", "다시 연결", "Reconectar", "Переподключить" },
    [STR_CLOUD_CONNECT]   = { "一键连接", "Connect", "接続", "연결", "Conectar", "Подключить" },
    [STR_CLOUD_TEST_CONN] =
        { "测试连接", "Test connection", "接続テスト", "연결 테스트", "Probar conexión", "Проверить связь" },
    [STR_CLOUD_DOWNLOAD_NOW] = { "立即下载", "Download", "ダウンロード", "다운로드", "Descargar", "Скачать" },
    [STR_CLOUD_UPLOAD_NOW]   = { "立即上传", "Upload", "アップロード", "업로드", "Subir", "Отправить" },
    [STR_CLOUD_SYNC_NOW]     = { "立即同步", "Sync", "同期", "동기화", "Sincronizar", "Синхр." },
    [STR_CLOUD_ADVANCED]     = { "高级选项", "Advanced", "詳細設定", "고급 옵션", "Avanzado", "Дополнительно" },
    [STR_CLOUD_USE_OAUTH] =
        { "切换为 OAuth 直接连接",
            "Switch to OAuth API",
            "OAuth 接続に切替",
            "OAuth 직접 연결",
            "Usar API OAuth",
            "Режим OAuth API" },
    [STR_CLOUD_USE_LOCAL] =
        { "切换为桌面客户端",
            "Switch to Desktop app",
            "デスクトップアプリへ",
            "데스크톱 앱 사용",
            "App de escritorio",
            "Приложение ПК" },
    [STR_CLOUD_DISCONNECT] = { "断开授权", "Disconnect", "連携解除", "연결 해제", "Desconectar", "Отключить" },
    [STR_CLOUD_WEBDAV_DESC] =
        { "原生 HTTP/HTTPS 直连 · 支持坚果云 / Nextcloud / Alist / 自建 NAS · 密码经 DPAPI 加密",
            "Native HTTP/HTTPS WebDAV · Supports Nextcloud / Alist / NAS · Password DPAPI-encrypted",
            "ネイティブ HTTP/HTTPS WebDAV · Nextcloud / Alist / NAS 対応 · DPAPI 暗号化",
            "기본 HTTP/HTTPS WebDAV · Nextcloud / Alist / NAS 지원 · DPAPI 암호화",
            "WebDAV HTTP/HTTPS nativo · Nextcloud / Alist / NAS · Cifrado DPAPI",
            "Нативный HTTP/HTTPS WebDAV · Nextcloud / Alist / NAS · Шифрование DPAPI" },
    [STR_CLOUD_RCLONE_DESC] =
        { "由 rclone 驱动 · 支持 rclone.conf 已配置远端 (S3 / SFTP / SMB / WebDAV / 网盘)",
            "Powered by rclone · Use any remote in rclone.conf (S3 / SFTP / SMB / WebDAV / Cloud)",
            "rclone 駆動 · rclone.conf のリモートに対応 (S3 / SFTP / SMB / WebDAV / クラウド)",
            "rclone 기반 · rclone.conf 원격 저장소 지원 (S3 / SFTP / SMB / WebDAV / 클라우드)",
            "Impulsado por rclone · Usa remotos de rclone.conf (S3 / SFTP / SMB / WebDAV / Nube)",
            "На базе rclone · Любые remote из rclone.conf (S3 / SFTP / SMB / WebDAV / Облако)" },
    [STR_CLOUD_RC_REMOTES] = { "已检测远端:", "Detected:", "検出済み:", "감지된 원격:", "Remotos:", "Найденные:" },
    [STR_CLOUD_RC_NO_REMOTES] =
        { "未检测到 rclone.conf 远端（可手动填写或点击刷新）",
            "No rclone.conf remotes found (type manually or refresh)",
            "rclone.conf にリモートがありません",
            "rclone.conf 원격을 찾을 수 없습니다",
            "Sin remotos en rclone.conf",
            "В rclone.conf нет remote" },
    [STR_CLOUD_RC_REFRESH] = { "刷新", "Refresh", "更新", "새로고침", "Actualizar", "Обновить" },
    [STR_CLOUD_RC_REMOTE_LBL] =
        { "远端目标 (Remote:Path)",
            "Remote target (remote:path)",
            "リモート先 (remote:path)",
            "원격 대상 (remote:path)",
            "Destino remoto (remote:path)",
            "Цель remote (remote:path)" },
    [STR_CLOUD_RC_REMOTE_HINT] =
        { "例如: myremote:GameSaver",
            "e.g. myremote:GameSaver",
            "例: myremote:GameSaver",
            "예: myremote:GameSaver",
            "Ej.: myremote:GameSaver",
            "Напр.: myremote:GameSaver" },
    [STR_CLOUD_RC_CFG_LBL] =
        { "rclone.conf 路径 (可选，留空使用系统默认)",
            "rclone.conf path (optional, blank = default)",
            "rclone.conf パス (任意・空欄=既定)",
            "rclone.conf 경로 (선택, 비우면 기본값)",
            "Ruta de rclone.conf (opcional)",
            "Путь к rclone.conf (необязательно)" },
    [STR_CLOUD_RC_CFG_HINT] =
        { "留空自动读取默认 rclone.conf",
            "Leave blank to use default rclone.conf",
            "空欄で既定の rclone.conf を使用",
            "비우면 기본 rclone.conf 사용",
            "Vacío para usar rclone.conf por defecto",
            "Пусто — использовать rclone.conf по умолчанию" },
    [STR_CLOUD_RC_BIN_OK] =
        { "已就绪: rclone 引擎可用",
            "Ready: rclone engine available",
            "準備完了: rclone 利用可能",
            "준비됨: rclone 엔진 사용 가능",
            "Listo: motor rclone disponible",
            "Готово: движок rclone доступен" },
    [STR_CLOUD_RC_BIN_MISSING] =
        { "未找到 rclone 可执行文件",
            "rclone executable not found",
            "rclone 実行ファイルが見つかりません",
            "rclone 실행 파일을 찾을 수 없습니다",
            "No se encontró el ejecutable rclone",
            "Исполняемый файл rclone не найден" },
    [STR_CLOUD_LOCAL_DESC] =
        { "已写入同步文件夹，由本机云盘客户端后台上传（写入前 SHA-256 校验）",
            "Written atomically with SHA-256 verification; uploaded by desktop client",
            "SHA-256 検証後に同期フォルダへ書込、クライアントが自動送信",
            "SHA-256 검증 후 동기화 폴더에 저장, 클라이언트가 자동 업로드",
            "Verificado con SHA-256; subido por la app de escritorio",
            "Запись с проверкой SHA-256; отправка через приложение ПК" },
    [STR_CLOUD_REMOTE_DIR] =
        { "远程目录", "Remote folder", "リモートフォルダ", "원격 폴더", "Carpeta remota", "Удалённая папка" },
    [STR_CLOUD_SAVE_BTN] = { "保存配置", "Save", "保存", "저장", "Guardar", "Сохранить" },
    [STR_CLOUD_GD_CID_LBL] =
        { "Google Client ID (留空使用内置 OAuth)",
            "Google Client ID (blank = built-in OAuth)",
            "Google Client ID (空欄=内蔵OAuth)",
            "Google Client ID (비우면 내장 OAuth)",
            "Google Client ID (vacío = OAuth integrado)",
            "Google Client ID (пусто = встроенный OAuth)" },
    [STR_CLOUD_GD_CID_HINT] =
        { "留空自动使用内置桌面 OAuth",
            "Leave blank for built-in desktop OAuth",
            "空欄で内蔵デスクトップ OAuth を使用",
            "비우면 내장 데스크톱 OAuth 사용",
            "Vacío para usar OAuth integrado",
            "Пусто — встроенный OAuth" },
    [STR_CLOUD_GD_SECRET_HINT] =
        { "留空使用内置配置",
            "Leave blank for built-in config",
            "空欄で内蔵設定を使用",
            "비우면 내장 설정 사용",
            "Vacío para configuración integrada",
            "Пусто — встроенная настройка" },
    [STR_CLOUD_OD_CID_LBL] =
        { "Azure Client ID (留空使用内置 OAuth)",
            "Azure Client ID (blank = built-in OAuth)",
            "Azure Client ID (空欄=内蔵OAuth)",
            "Azure Client ID (비우면 내장 OAuth)",
            "Azure Client ID (vacío = OAuth integrado)",
            "Azure Client ID (пусто = встроенный OAuth)" },
    [STR_CLOUD_OD_CID_HINT] =
        { "留空自动使用内置浏览器 OAuth 登录",
            "Leave blank for built-in browser OAuth",
            "空欄で内蔵ブラウザ OAuth を使用",
            "비우면 내장 브라우저 OAuth 사용",
            "Vacío para OAuth en navegador",
            "Пусто — встроенный вход OAuth" },
    [STR_CLOUD_FORCE_OAUTH] =
        { "强制使用 OAuth API (忽略本地客户端)",
            "Force OAuth API (ignore desktop app)",
            "OAuth API を強制 (デスクトップ版を無視)",
            "OAuth API 강제 사용 (로컬 앱 무시)",
            "Forzar API OAuth (ignorar app local)",
            "Принудительно OAuth API (без приложения ПК)" },
    [STR_CLOUD_IMPORT_JSON] =
        { "导入 OAuth JSON",
            "Import OAuth JSON",
            "OAuth JSON 読込",
            "OAuth JSON 가져오기",
            "Importar JSON OAuth",
            "Импорт OAuth JSON" },
    [STR_CLOUD_WD_PRESETS] = { "快捷预设:", "Presets:", "プリセット:", "프리셋:", "Preajustes:", "Пресеты:" },
    [STR_CLOUD_WD_URL_LBL] =
        { "服务器地址 (URL)", "Server URL", "サーバー URL", "서버 주소 (URL)", "URL del servidor", "URL сервера" },
    [STR_CLOUD_WD_URL_HINT] =
        { "例如: https://dav.jianguoyun.com/dav/game_saver",
            "e.g. https://cloud.example.com/remote.php/dav/files/user/GameSaver",
            "例: https://cloud.example.com/dav/GameSaver",
            "예: https://cloud.example.com/dav/GameSaver",
            "Ej.: https://nube.ejemplo.com/dav/GameSaver",
            "Напр.: https://cloud.example.com/dav/GameSaver" },
    [STR_CLOUD_WD_USER_LBL] = { "用户名", "Username", "ユーザー名", "사용자 이름", "Usuario", "Пользователь" },
    [STR_CLOUD_WD_USER_HINT] =
        { "WebDAV 用户名 / 邮箱",
            "WebDAV username or email",
            "WebDAV ユーザー名 / メール",
            "WebDAV 사용자 이름 / 이메일",
            "Usuario o correo WebDAV",
            "Логин или email WebDAV" },
    [STR_CLOUD_WD_PASS_LBL] =
        { "密码 / 应用专用密码",
            "Password / App password",
            "パスワード / アプリパスワード",
            "비밀번호 / 앱 비밀번호",
            "Contraseña / Clave de app",
            "Пароль / пароль приложения" },
    [STR_CLOUD_WD_PASS_HINT] =
        { "输入密码或应用专用密码",
            "Enter password or app password",
            "パスワードを入力",
            "비밀번호 입력",
            "Introduce la contraseña",
            "Введите пароль" },
    [STR_CLOUD_WD_DPAPI_HINT] =
        { "凭据通过 Windows DPAPI 本机加密存储",
            "Credentials encrypted locally via Windows DPAPI",
            "認証情報は Windows DPAPI でローカル暗号化",
            "자격 증명은 Windows DPAPI로 로컬 암호화",
            "Credenciales cifradas con Windows DPAPI",
            "Данные шифруются локально через Windows DPAPI" },

    // Scheduled / Daily-Timepoint Backup
    [STR_SCHED_TITLE] =
        { "定时 / 定点备份",
            "Scheduled Backup",
            "定時・指定時刻バックアップ",
            "예약 / 정각 백업",
            "Copia programada",
            "По расписанию" },
    [STR_SCHED_RUN_NOW]     = { "立即执行", "Run now", "今すぐ実行", "지금 실행", "Ejecutar", "Запустить" },
    [STR_SCHED_BY_INTERVAL] = { "按间隔", "Interval", "一定間隔", "간격별", "Intervalo", "Интервал" },
    [STR_SCHED_DAILY_AT]    = { "每日定点", "Daily time", "毎日指定時刻", "매일 정각", "Hora diaria", "Ежедневно" },
    [STR_SCHED_ACT_BACKUP_UP] =
        { "备份并上传",
            "Back up & upload",
            "バックアップと送信",
            "백업 및 업로드",
            "Copiar y subir",
            "Копия и отправка" },
    [STR_SCHED_ACT_UP_ONLY] =
        { "仅上传云端", "Upload only", "クラウド送信のみ", "클라우드 업로드만", "Solo subir", "Только отправка" },
    [STR_SCHED_ACT_BIDIR] =
        { "双向同步", "Two-way sync", "双方向同期", "양방향 동기화", "Bidireccional", "Двусторонняя" },
    [STR_SCHED_NEXT]    = { "下次", "Next", "次回", "다음", "Próxima", "След." },
    [STR_SCHED_INT_15M] = { "每 15 分钟", "Every 15 min", "15 分ごと", "15분마다", "Cada 15 min", "Каждые 15 мин" },
    [STR_SCHED_INT_30M] = { "每 30 分钟", "Every 30 min", "30 分ごと", "30분마다", "Cada 30 min", "Каждые 30 мин" },
    [STR_SCHED_INT_1H]  = { "每 1 小时", "Every 1 hour", "1 時間ごと", "1시간마다", "Cada 1 hora", "Каждый 1 ч" },
    [STR_SCHED_INT_2H]  = { "每 2 小时", "Every 2 hours", "2 時間ごと", "2시간마다", "Cada 2 horas", "Каждые 2 ч" },
    [STR_SCHED_INT_4H]  = { "每 4 小时", "Every 4 hours", "4 時間ごと", "4시간마다", "Cada 4 horas", "Каждые 4 ч" },
    [STR_SCHED_INT_6H]  = { "每 6 小时", "Every 6 hours", "6 時間ごと", "6시간마다", "Cada 6 horas", "Каждые 6 ч" },
    [STR_SCHED_INT_12H] =
        { "每 12 小时", "Every 12 hours", "12 時間ごと", "12시간마다", "Cada 12 horas", "Каждые 12 ч" },
    [STR_SCHED_INT_24H] =
        { "每 24 小时", "Every 24 hours", "24 時間ごと", "24시간마다", "Cada 24 horas", "Каждые 24 ч" },

    // Tab 4: Logs
    [STR_LOG_TITLE] =
        { "运行日志", "Activity Logs", "動作ログ", "실행 로그", "Registro de actividad", "Журнал событий" },
    [STR_LOG_FILTER_LABEL] = { "筛选:", "Filter:", "絞り込み:", "필터:", "Filtro:", "Фильтр:" },
    [STR_LOG_FILTER_ALL]   = { "全部日志", "All logs", "すべて", "전체", "Todos", "Все" },
    [STR_LOG_FILTER_INFO]  = { "仅信息", "Info only", "情報のみ", "정보만", "Solo info", "Только инфо" },
    [STR_LOG_FILTER_WARN]  = { "仅警告", "Warnings", "警告のみ", "경고만", "Avisos", "Предупр." },
    [STR_LOG_FILTER_ERR]   = { "仅错误", "Errors only", "エラーのみ", "오류만", "Errores", "Ошибки" },
    [STR_LOG_REFRESH]      = { "刷新", "Refresh", "更新", "새로고침", "Actualizar", "Обновить" },
    [STR_LOG_COPY_ALL]     = { "复制全部", "Copy all", "すべてコピー", "전체 복사", "Copiar todo", "Копировать" },
    [STR_LOG_OPEN_DIR] =
        { "打开日志目录", "Open folder", "フォルダを開く", "폴더 열기", "Abrir carpeta", "Папка логов" },
    [STR_LOG_CLEAR] = { "清空日志", "Clear logs", "ログ削除", "로그 지우기", "Limpiar", "Очистить" },
    [STR_LOG_EMPTY] =
        { "暂无运行日志。执行扫描、备份、还原、导出或云同步后将显示在此处。",
            "No activity logs yet. Scan, backup, restore, export, or cloud sync events will appear here.",
            "ログはまだありません。スキャンやバックアップ、クラウド同期の記録がここに表示されます。",
            "실행 로그가 없습니다. 검색, 백업, 복원 또는 클라우드 동기화 기록이 여기에 표시됩니다.",
            "Aún no hay registros. Los eventos de escaneo, copia y sincronización aparecerán aquí.",
            "Записей пока нет. События сканирования, копирования и синхронизации появятся здесь." },

    // Tab 5: Settings
    [STR_SET_TITLE] = { "设置", "Settings", "設定", "설정", "Ajustes", "Настройки" },
    [STR_SET_AGENT_CARD] =
        { "后台守护服务 (GameSaver / gs)",
            "Background Service (GameSaver / gs)",
            "バックグラウンドサービス (GameSaver / gs)",
            "백그라운드 서비스 (GameSaver / gs)",
            "Servicio en segundo plano (GameSaver / gs)",
            "Фоновая служба (GameSaver / gs)" },
    [STR_SET_AGENT_STOP] =
        { "退出后台服务", "Stop service", "サービス停止", "서비스 중지", "Detener servicio", "Остановить" },
    [STR_SET_AGENT_START] =
        { "启动后台服务", "Start service", "サービス開始", "서비스 시작", "Iniciar servicio", "Запустить" },
    [STR_SET_AGENT_PAUSE]  = { "暂停监控", "Pause", "一時停止", "일시정지", "Pausar", "Пауза" },
    [STR_SET_AGENT_RESUME] = { "恢复监控", "Resume", "再開", "재개", "Reanudar", "Продолжить" },
    [STR_SET_GENERAL_CARD] =
        { "常规与备份策略",
            "General & Backup",
            "一般・バックアップ設定",
            "일반 및 백업 설정",
            "General y copias",
            "Основные и копии" },
    [STR_SET_LANGUAGE]     = { "界面语言:", "Language:", "言語:", "언어:", "Idioma:", "Язык:" },
    [STR_SET_THEME]        = { "外观主题:", "Appearance:", "外観:", "테마:", "Tema:", "Тема:" },
    [STR_SET_THEME_SYSTEM] = { "跟随系统", "System", "システム設定", "시스템 설정", "Sistema", "Системная" },
    [STR_SET_THEME_DARK]   = { "深色", "Dark", "ダーク", "다크", "Oscuro", "Тёмная" },
    [STR_SET_THEME_LIGHT]  = { "浅色", "Light", "ライト", "라이트", "Claro", "Светлая" },
    [STR_SET_BACKUP_DIR] =
        { "本地备份存储目录",
            "Local backup directory",
            "ローカル保存先フォルダ",
            "로컬 백업 저장 폴더",
            "Carpeta de copias locales",
            "Папка локальных копий" },
    [STR_SET_BROWSE] = { "浏览...", "Browse...", "参照...", "찾아보기...", "Explorar...", "Обзор..." },
    [STR_SET_AUTOSTART] =
        { "开机自启动后台服务",
            "Start service with Windows",
            "Windows起動時に自動実行",
            "Windows 시작 시 자동 실행",
            "Iniciar con Windows",
            "Запуск с Windows" },
    [STR_SET_NOTIFY] =
        { "游戏退出备份后显示通知",
            "Notify after game-exit backup",
            "終了後バックアップ時に通知",
            "종료 후 백업 완료 알림",
            "Notificar al respaldar",
            "Уведомлять после копии" },
    [STR_SET_AUTO_SYNC] =
        { "备份变化后自动上传云端",
            "Auto-upload after backup",
            "バックアップ後に自動送信",
            "백업 후 자동 클라우드 업로드",
            "Subir tras hacer copia",
            "Автоотправка после копии" },
    [STR_SET_ALL_ACCOUNTS] =
        { "备份同一游戏的所有账号存档",
            "Back up all launcher accounts",
            "全アカウントのセーブを対象",
            "모든 플랫폼 계정 백업",
            "Copiar todas las cuentas",
            "Копии всех аккаунтов" },
    [STR_SET_MAX_BACKUPS] =
        { "每款游戏保留版本数 (不含固定):",
            "Versions kept per game (excl. pinned):",
            "ゲーム毎の保持数 (固定除く):",
            "게임당 보관 수 (고정 제외):",
            "Versiones por juego:",
            "Версий на игру:" },
    [STR_SET_LOG_CARD] =
        { "日志存储与自动清理 (~/GameSaver/logs)",
            "Log Retention (~/GameSaver/logs)",
            "ログ保存と自動削除 (~/GameSaver/logs)",
            "로그 보관 정책 (~/GameSaver/logs)",
            "Retención de registros",
            "Хранение журналов" },
    [STR_SET_LOG_DAYS] =
        { "日志保留天数 (1~90):",
            "Keep days (1-90):",
            "保持日数 (1~90):",
            "보관 일수 (1~90):",
            "Días (1-90):",
            "Дней (1-90):" },
    [STR_SET_LOG_MB] =
        { "日志总大小上限 MB (1~100):",
            "Max total size MB (1-100):",
            "最大容量 MB (1~100):",
            "최대 크기 MB (1~100):",
            "Tamaño máx. MB:",
            "Макс. размер МБ:" },
    [STR_SET_PERF_CARD] =
        { "并行加速设置 (1 ~ 32)",
            "Concurrency (1-32)",
            "並列処理設定 (1~32)",
            "병렬 처리 설정 (1~32)",
            "Concurrencia (1-32)",
            "Параллелизм (1-32)" },
    [STR_SET_LOCAL_CONC] = { "本地备份并发:", "Local:", "ローカル:", "로컬:", "Local:", "Локально:" },
    [STR_SET_UP_CONC]    = { "云端上传并发:", "Upload:", "送信:", "업로드:", "Subida:", "Отправка:" },
    [STR_SET_DOWN_CONC]  = { "云端下载并发:", "Download:", "取得:", "다운로드:", "Descarga:", "Загрузка:" },
    [STR_SET_SCHED_CARD] =
        { "定时自动备份与上传",
            "Scheduled Backup & Upload",
            "スケジュール自動実行",
            "예약 자동 백업 및 업로드",
            "Programación automática",
            "Расписание" },
    [STR_SET_VERIFY_CARD] =
        { "完整性校验设置",
            "Integrity Verification",
            "整合性検証",
            "무결성 검증",
            "Verificación de integridad",
            "Проверка целостности" },
    [STR_SET_ABOUT_CARD] = { "关于", "About", "バージョン情報", "정보", "Acerca de", "О программе" },

    [STR_SORT_NAME_ASC] =
        { "名称 A → Z", "Name (A → Z)", "名前 (A → Z)", "이름 (A → Z)", "Nombre (A → Z)", "Имя (А → Я)" },
    [STR_SORT_NAME_DESC] =
        { "名称 Z → A", "Name (Z → A)", "名前 (Z → A)", "이름 (Z → A)", "Nombre (Z → A)", "Имя (Я → А)" },
    [STR_SORT_SAVE_NEW] =
        { "存档时间 (最新)",
            "Save Time (New)",
            "セーブ日時 (新しい順)",
            "세이브 시간 (최신)",
            "Guardado (reciente)",
            "Сохранение (новые)" },
    [STR_SORT_SAVE_OLD] =
        { "存档时间 (最早)",
            "Save Time (Old)",
            "セーブ日時 (古い順)",
            "세이브 시간 (오래된)",
            "Guardado (antiguo)",
            "Сохранение (старые)" },
    [STR_SORT_BACKUP_NEW] =
        { "备份时间 (最新)",
            "Backup Time (New)",
            "バックアップ日時 (新しい順)",
            "백업 시간 (최신)",
            "Copia (reciente)",
            "Копия (новые)" },
    [STR_SORT_BACKUP_OLD] =
        { "备份时间 (最早)",
            "Backup Time (Old)",
            "バックアップ日時 (古い順)",
            "백업 시간 (오래된)",
            "Copia (antigua)",
            "Копия (старые)" },
    [STR_SORT_SIZE_DESC] =
        { "大小 (从大到小)",
            "Size (Desc)",
            "サイズ (大きい順)",
            "크기 (큰 순)",
            "Tamaño (mayor)",
            "Размер (по убыв.)" },
    [STR_SORT_SIZE_ASC] =
        { "大小 (从小到大)",
            "Size (Asc)",
            "サイズ (小さい順)",
            "크기 (작은 순)",
            "Tamaño (menor)",
            "Размер (по возр.)" },
    [STR_SORT_VERSIONS_DESC] =
        { "版本数 (从多到少)",
            "Versions (Most)",
            "バージョン数 (多い順)",
            "버전 수 (많은 순)",
            "Versiones (más)",
            "Версий (больше)" },
    [STR_HIST_NO_MATCH] =
        { "未找到匹配的备份游戏",
            "No matching backed-up games",
            "一致するバックアップがありません",
            "일치하는 백업 게임 없음",
            "Sin copias coincidentes",
            "Совпадений не найдено" },
    [STR_HIST_NO_GAME_BACKUP] =
        { "该游戏暂无本地备份记录，请先点击「立即备份」",
            "No local backups for this game yet — click 'Back up' first",
            "このゲームのバックアップはまだありません",
            "이 게임의 로컬 백업이 아직 없습니다",
            "Aún no hay copias de este juego",
            "Локальных копий этой игры пока нет" },
    [STR_HIST_SORT_BY] = { "排序方式", "Sort by", "並び替え", "정렬 기준", "Ordenar por", "Сортировка" },
    [STR_HIST_SORT_RECENT] =
        { "最近备份", "Recent backup", "最近のバックアップ", "최근 백업", "Copia reciente", "Недавняя копия" },
    [STR_HIST_SORT_ALPHA] = { "按字母顺序", "Alphabetical", "名前順", "가나다/알파벳순", "Alfabético", "По алфавиту" },
    [STR_HIST_SORT_SIZE]  = { "存档大小", "Backup size", "サイズ順", "백업 크기", "Tamaño", "По размеру" },
    [STR_HIST_SORT_COUNT] = { "版本数量", "Version count", "バージョン数", "버전 수", "Versiones", "По числу версий" },
    [STR_HIST_VIEW_MODE]  = { "视图模式:", "View as:", "表示形式:", "보기 모드:", "Ver como:", "Вид:" },
    [STR_SET_CLOSE_TO_TRAY] =
        { "关闭窗口时隐藏到托盘",
            "Hide window to tray on close",
            "閉じる時にトレイへ格納",
            "닫을 때 트레이로 숨기기",
            "Ocultar en bandeja al cerrar",
            "Сворачивать в трей при закрытии" },
    [STR_SET_HIDE_TRAY] =
        { "隐藏系统托盘图标",
            "Hide system tray icon",
            "システムトレイアイコンを隠す",
            "시스템 트레이 아이콘 숨기기",
            "Ocultar icono de bandeja",
            "Скрыть значок в трее" },
    [STR_TRAY_HIDE_WINDOW] =
        { "隐藏到托盘", "Hide to tray", "トレイに隠す", "트레이로 숨기기", "Ocultar en bandeja", "Скрыть в трей" },

    [STR_AUTO_BK_TITLE] =
        { "自动备份策略",
            "Automatic Backup",
            "自動バックアップ方式",
            "자동 백업 방식",
            "Copia automática",
            "Автокопирование" },
    [STR_AUTO_BK_MODE_IMM] =
        { "立即备份 (游戏结束)",
            "Immediate (On game exit)",
            "即時 (ゲーム終了時)",
            "즉시 백업 (게임 종료 시)",
            "Inmediata (al salir)",
            "Сразу (после выхода)" },
    [STR_AUTO_BK_MODE_SCHED] =
        { "按时备份", "Scheduled", "定時バックアップ", "예약 백업", "Programada", "По расписанию" },
    [STR_AUTO_BK_PILL_IMM] =
        { "退出后备份并同步",
            "Back up & sync on exit",
            "終了時に保存・同期",
            "종료 시 백업 및 동기화",
            "Copia y sincronización al salir",
            "Копия и синхронизация при выходе" },
    [STR_AUTO_BK_PILL_IMM_LOCAL] =
        { "游戏结束即本地备份",
            "Back up locally on exit",
            "終了時に即ローカル保存",
            "종료 즉시 로컬 백업",
            "Copia local al salir",
            "Локальная копия при выходе" },
    [STR_AUTO_BK_SUB_IMM] =
        { "退出游戏后，只有进度发生变化才会创建新的本地备份。",
            "Creates a local backup on game exit only if the save has changed.",
            "ゲーム終了時にセーブが変更された場合だけ新しいバックアップを作成します。",
            "게임 종료 시 저장이 변경된 경우에만 로컬 백업을 만듭니다.",
            "Al salir, solo crea una copia local si la partida ha cambiado.",
            "При выходе создаётся локальная копия только для изменённых сохранений." },
    [STR_AUTO_BK_SUB_SCHED] =
        { "游戏退出时不立即触发 · 按设定时间或间隔统一执行",
            "Skips game-exit trigger · Runs on your configured schedule",
            "終了時は実行せず、指定間隔または時刻にまとめて実行",
            "게임 종료 시 건너뛰고 지정된 시간/간격에 일괄 실행",
            "Sin copia al salir · Se ejecuta según el horario",
            "Без копии при выходе · Запуск строго по расписанию" },
    [STR_CLOUD_HERO_SUB_SCHED] =
        { "当前为按时备份模式 · 到点自动检测存档变化并同步云端",
            "Scheduled backup mode active · Syncs changed saves on schedule",
            "定時バックアップ有効 · 指定時刻に変化分を自動同期",
            "예약 백업 모드 활성 · 지정 시간에 변경된 세이브 자동 동기화",
            "Modo programado activo · Sincroniza cambios según horario",
            "Режим по расписанию · Синхронизация изменений по графику" },
    [STR_CLOUD_MODE_WEB_OAUTH] = { "网页授权", "Web OAuth", "Web 認証", "웹 인증", "Auth web", "Веб-вход" },
    [STR_CLOUD_GD_WEB_AUTH_BTN] =
        { "谷歌网页授权",
            "Google Web Auth",
            "Google Web 認証",
            "Google 웹 인증",
            "Autorizar en Google",
            "Вход через Google" },
    [STR_CLOUD_WEB_REAUTH_BTN] =
        { "重新网页授权", "Re-authorize Web", "Web 再認証", "웹 재인증", "Reautorizar web", "Переавторизовать" },
    [STR_CLOUD_GD_WEB_UNAUTH_DESC] =
        { "点击「谷歌网页授权」在浏览器登录并允许 Game Saver 访问 Google 云端硬盘",
            "Click 'Google Web Auth' to sign in via browser and grant Google Drive access",
            "ブラウザで Google にログインしドライブへのアクセスを許可します",
            "브라우저에서 Google 로그인 후 드라이브 접근을 허용합니다",
            "Inicia sesión en el navegador para autorizar Google Drive",
            "Войдите в браузере и разрешите доступ к Google Диску" },
    [STR_HIST_VER_CHANGED] =
        { "所选备份版本已变更，请重新选择",
            "Selected backup version changed, please reselect",
            "選択したバックアップバージョンが変更されました。再選択してください",
            "선택한 백업 버전이 변경되었습니다. 다시 선택해 주세요",
            "La versión de copia seleccionada cambió, vuelve a seleccionarla",
            "Выбранная версия копии изменилась, выберите заново" },

    [STR_LIB_DETAIL_SETTINGS] = { "详细设置", "Details", "詳細設定", "상세 설정", "Detalles", "Настройки" },
    [STR_CLOUD_MODE_DOWNLOAD] =
        { "仅下载", "Download Only", "ダウンロードのみ", "다운로드 전용", "Solo descarga", "Только загрузка" },
    [STR_CLOUD_DOWNLOAD_ALL] =
        { "立即下载", "Download now", "今すぐダウンロード", "지금 다운로드", "Descargar ahora", "Скачать сейчас" },
    [STR_CLOUD_BIDIR_NEWEST_HINT] =
        { "按存档修改时间同步。云端进度较新时，先保留本机快照再还原。",
            "Uses the newest save. Before restoring a newer cloud save, a local snapshot is kept.",
            "最新のセーブを優先し、クラウドから復元する前にローカルのコピーを残します。",
            "최신 저장을 우선하며 클라우드에서 복원하기 전에 로컬 사본을 보관합니다.",
            "Usa la partida más reciente y guarda una copia local antes de restaurar.",
            "Выбирает новое сохранение и создаёт копию перед восстановлением из облака." },
    [STR_CLOUD_DOWNLOAD_HINT] =
        { "只把缺少的版本下载到备份库，当前游戏进度保持不变。",
            "Downloads missing backups to your library and leaves current game progress intact.",
            "未取得のバックアップだけを追加します。現在のセーブは変わりません。",
            "없는 백업만 추가하며 현재 게임 진행 상황은 유지됩니다.",
            "Descarga las copias que faltan y conserva tu partida actual.",
            "Скачивает недостающие копии, сохраняя текущий прогресс." },
    [STR_SET_SYNC_AFTER_BACKUP] =
        { "备份后按所选模式同步",
            "Sync after backup using the selected mode",
            "バックアップ後に選択モードで同期",
            "백업 후 선택한 방식으로 동기화",
            "Sincronizar tras cada copia",
            "Синхронизация после копирования" },
    [STR_SCHED_ACT_CLOUD_DL] =
        { "仅下载云端存档",
            "Download cloud saves only",
            "クラウドからダウンロードのみ",
            "클라우드 세이브 다운로드만",
            "Solo descargar de la nube",
            "Только загрузка из облака" },
    [STR_MODAL_GAME_DETAILS_TITLE] =
        { "游戏详细设置",
            "Game Details & Settings",
            "ゲーム詳細設定",
            "게임 상세 설정",
            "Detalles y ajustes del juego",
            "Параметры игры" },
    [STR_MODAL_SAVE_PATH] =
        { "存档位置", "Save Location", "セーブ場所", "세이브 위치", "Ubicación de partida", "Путь сохранений" },
    [STR_MODAL_INSTALL_PATH] =
        { "游戏安装目录",
            "Install Directory",
            "インストール先",
            "게임 설치 폴더",
            "Carpeta de instalación",
            "Папка установки" },
    [STR_MODAL_INSTALL_NOT_FOUND] =
        { "未检测到本机安装目录（可手动指定）",
            "Local install folder not detected (set manually)",
            "インストール先が未検出です（手動指定可）",
            "설치 폴더를 찾지 못했습니다 (수동 지정 가능)",
            "Carpeta de instalación no detectada (ajustar manualmente)",
            "Папка установки не найдена (можно указать вручную)" },
    [STR_MODAL_BACKUP_OVERVIEW] =
        { "备份概览", "Backup Summary", "バックアップ概要", "백업 요약", "Resumen de copias", "Сводка копий" },
    [STR_MODAL_AUTO_BACKUP_GAME] =
        { "退出游戏时后台自动备份",
            "Auto-backup in background on game exit",
            "ゲーム終了時に自動バックアップ",
            "게임 종료 시 백그라운드 자동 백업",
            "Copia automática al salir del juego",
            "Автокопия в фоне при выходе из игры" },
    [STR_MODAL_AUTO_BACKUP_DESC] =
        { "关闭后 gs 后台服务将跳过此游戏的自动监控备份",
            "When off, the gs background service skips auto-monitoring this game",
            "オフにすると gs バックグラウンドサービスはこのゲームの自動監視をスキップします",
            "끄면 gs 백그라운드 서비스가 이 게임의 자동 모니터링 백업을 건너뜁니다",
            "Al desactivar, el servicio gs omitirá la copia automática de este juego",
            "Если выключено, фоновая служба gs пропустит автокопирование этой игры" },
    [STR_MODAL_CHANGE_DIR] =
        { "更改目录", "Change Folder", "フォルダ変更", "폴더 변경", "Cambiar carpeta", "Сменить папку" },
    [STR_MODAL_RESET_DIR] = { "重置默认", "Reset", "リセット", "기본값 복원", "Restablecer", "Сбросить" },
    [STR_MODAL_SYNC_THIS_GAME] =
        { "云同步此游戏",
            "Cloud Sync Game",
            "このゲームをクラウド同期",
            "이 게임 클라우드 동기화",
            "Sincronizar juego",
            "Синхр. игру" },
    [STR_MODAL_VIEW_HISTORY] =
        { "版本与还原", "History & Restore", "履歴と復元", "기록 및 복원", "Historial", "История" },
    [STR_MODAL_CLOSE]  = { "关闭", "Close", "閉じる", "닫기", "Cerrar", "Закрыть" },
    [STR_MODAL_CANCEL] = { "取消", "Cancel", "キャンセル", "취소", "Cancelar", "Отмена" },
    [STR_MODAL_RESTORE_TITLE] =
        { "存档还原确认",
            "Confirm Save Restore",
            "セーブ復元の確認",
            "세이브 복원 확인",
            "Confirmar restauración",
            "Подтверждение восстановления" },
    [STR_MODAL_RESTORE_CONFLICT_TITLE] =
        { "存档还原冲突确认",
            "Restore Conflict Warning",
            "セーブ復元の競合確認",
            "세이브 복원 충돌 확인",
            "Conflicto al restaurar",
            "Конфликт при восстановлении" },
    [STR_MODAL_RESTORE_GAME_LBL] = { "目标游戏", "Game", "対象ゲーム", "대상 게임", "Juego", "Игра" },
    [STR_MODAL_RESTORE_VER_LBL] =
        { "还原版本", "Backup Version", "復元バージョン", "복원 버전", "Versión de copia", "Версия копии" },
    [STR_MODAL_RESTORE_NEWER_WARN] =
        { "检测到本机当前存档修改时间比所选备份更新，继续还原将覆盖最新进度。",
            "Your current local save is newer than this backup. Restoring will overwrite newer progress.",
            "現在のローカルセーブはこのバックアップより新しいです。続行すると上書きされます。",
            "현재 로컬 세이브가 선택한 백업보다 최신입니다. 계속하면 최신 진행도를 덮어씁니다.",
            "Tu partida local actual es más reciente que esta copia. Restaurar sobrescribirá el progreso.",
            "Текущее локальное сохранение новее выбранной копии. Восстановление перезапишет прогресс." },
    [STR_MODAL_RESTORE_BODY] =
        { "还原前会自动备份当前进度，保留独立的画面和按键设置。",
            "A local PreRestore safety snapshot will be created automatically before replacement; graphics and "
            "keybindings are preserved.",
            "復元前に PreRestore 保護スナップショットを自動作成します。画質やキー設定は保持されます。",
            "복원 전 PreRestore 로컬 보호 스냅샷을 자동 생성하며, 그래픽 및 키 설정은 유지됩니다.",
            "Se creará automáticamente una copia PreRestore de seguridad antes de reemplazar; los ajustes gráficos se "
            "conservan.",
            "Перед заменой автоматически создаётся защитный снимок PreRestore; настройки графики и управления "
            "сохраняются." },
    [STR_MODAL_CONFIRM_RESTORE_BTN] =
        { "确认还原", "Restore Now", "復元する", "복원 확인", "Restaurar", "Восстановить" },
    [STR_MODAL_DELETE_TITLE] =
        { "删除备份版本",
            "Delete Backup Version",
            "バックアップの削除",
            "백업 버전 삭제",
            "Eliminar versión de copia",
            "Удалить версию копии" },
    [STR_MODAL_DELETE_BODY] =
        { "确定将备份版本 %s 移入回收站吗？",
            "Move backup version %s to the Recycle Bin?",
            "バックアップ %s をごみ箱に移動しますか？",
            "백업 버전 %s 항목을 휴지통으로 이동하시겠습니까?",
            "¿Mover la versión de copia %s a la Papelera de reciclaje?",
            "Переместить версию копии %s в Корзину?" },
    [STR_MODAL_DELETE_SKIP] =
        { "不再提醒", "Don’t ask again", "次回から確認しない", "다시 묻지 않기", "No volver a preguntar", "Больше не спрашивать" },
    [STR_SET_CONFIRM_DELETE_VERSION] =
        { "删除备份版本前确认",
            "Ask before deleting a backup version",
            "バックアップの削除前に確認する",
            "백업 버전 삭제 전 확인",
            "Confirmar antes de eliminar una copia",
            "Подтверждать удаление версии копии" },
    [STR_DELETE_VERSION_OK] =
        { "备份版本已移入回收站",
            "Backup version moved to the Recycle Bin.",
            "バックアップをごみ箱に移動しました。",
            "백업 버전을 휴지통으로 이동했습니다.",
            "Copia movida a la papelera.",
            "Версия копии перемещена в корзину." },
    [STR_DELETE_VERSION_FAILED] =
        { "无法将备份版本移入回收站。",
            "Could not move this backup to the Recycle Bin.",
            "バックアップをごみ箱に移動できませんでした。",
            "백업을 휴지통으로 이동할 수 없습니다.",
            "No se pudo mover la copia a la papelera.",
            "Не удалось переместить копию в корзину." },
    [STR_DELETE_PREF_FAILED] =
        { "无法保存删除确认设置。",
            "Could not save the deletion preference.",
            "削除確認の設定を保存できませんでした。",
            "삭제 확인 설정을 저장하지 못했습니다.",
            "No se pudo guardar la preferencia de eliminación.",
            "Не удалось сохранить настройку подтверждения удаления." },
    [STR_MODAL_DELETE_BTN] =
        { "移入回收站", "Move to Recycle Bin", "ごみ箱へ移動", "휴지통으로 이동", "Mover a la papelera", "В корзину" },
    [STR_MODAL_CLEAR_LOGS_TITLE] =
        { "清空日志", "Clear Activity Logs", "ログの消去", "로그 지우기", "Limpiar registros", "Очистить журнал" },
    [STR_MODAL_CLEAR_LOGS_BODY] =
        { "确定清空当前日志文件吗？",
            "Are you sure you want to clear the current activity log file?",
            "現在のログファイルを消去しますか？",
            "현재 로그 파일을 비우시겠습니까?",
            "¿Seguro que deseas vaciar el archivo de registro actual?",
            "Вы уверены, что хотите очистить текущий файл журнала?" },
    [STR_MODAL_DISCONNECT_TITLE] =
        { "断开云盘连接",
            "Disconnect Cloud Drive",
            "クラウド連携の解除",
            "클라우드 연결 해제",
            "Desconectar nube",
            "Отключить облако" },
    [STR_MODAL_DISCONNECT_BODY] =
        { "确定断开 %s 授权并清除本地已保存的令牌吗？",
            "Disconnect %s and clear locally saved credentials?",
            "%s の連携を解除し、保存されたトークンを消去しますか？",
            "%s 연결을 해제하고 로컬에 저장된 토큰을 지우시겠습니까?",
            "¿Desconectar %s y borrar las credenciales guardadas localmente?",
            "Отключить %s и удалить сохранённые локально токены?" },
    [STR_SET_ACTIVE_NONE] =
        { "当前无运行游戏",
            "No game running",
            "実行中のゲームなし",
            "실행 중인 게임 없음",
            "Ningún juego en ejecución",
            "Нет запущенных игр" },
    [STR_SET_ABOUT_DESC] =
        { "多来源存档规则 · 当前游戏库收录 %zu 款游戏",
            "Multi-source save rules · %zu games in your database",
            "複数のソースを統合 · 登録ゲーム %zu 本",
            "여러 출처의 저장 규칙 · 게임 %zu개",
            "Reglas de varias fuentes · %zu juegos",
            "Правила из разных источников · Игр в базе: %zu" },
    [STR_SET_OPEN_CONFIG_DIR] =
        { "打开配置目录",
            "Open Config Folder",
            "設定フォルダを開く",
            "설정 폴더 열기",
            "Abrir carpeta de config.",
            "Папка настроек" },
    [STR_MODAL_BADGE_INSTALLED] = { "已安装", "Installed", "インストール済", "설치됨", "Instalado", "Установлена" },
    [STR_MODAL_BADGE_NOT_INSTALLED] =
        { "未安装", "Not installed", "未インストール", "미설치", "No instalado", "Не установлена" },
    [STR_MODAL_EXPORT_ZIP] =
        { "导出 .zip", "Export .zip", ".zip 書出", ".zip 내보내기", "Exportar .zip", "Экспорт .zip" },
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
