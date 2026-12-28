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

static const char* const k_strings[ STR_COUNT ][ SV_LANG_COUNT ] = {
    [STR_APP_SUBTITLE] =
        { "游戏存档云端管家",
            "Game Save Cloud Manager",
            "ゲームセーブ管理",
            "게임 세이브 클라우드",
            "Gestor de partidas en la nube",
            "Облачный менеджер сохранений" },
    [STR_NAV_LIBRARY] = { "游戏库", "Library", "ライブラリ", "라이브러리", "Biblioteca", "Библиотека" },
    [STR_NAV_HISTORY] = { "版本与还原", "History", "履歴と復元", "기록 및 복원", "Historial", "История" },
    [STR_NAV_CUSTOM] = { "自定义游戏", "Custom Games", "カスタムゲーム", "사용자 지정", "Juegos propios", "Свои игры" },
    [STR_NAV_CLOUD]  = { "云同步", "Cloud Sync", "クラウド", "클라우드", "Nube", "Облако" },
    [STR_NAV_LOGS]   = { "日志", "Logs", "ログ", "로그", "Registro", "Журнал" },
    [STR_NAV_SETTINGS] = { "设置", "Settings", "設定", "설정", "Ajustes", "Настройки" },

    [STR_AGENT_RUNNING] =
        { "后台守护中",
            "Agent running",
            "バックグラウンド実行中",
            "백그라운드 실행 중",
            "En segundo plano",
            "Работает в фоне" },
    [STR_AGENT_PAUSED] =
        { "后台守护已暂停", "Agent paused", "バックグラウンド一時停止", "백그라운드 일시정지", "En pausa", "На паузе" },
    [STR_AGENT_STOPPED] =
        { "后台服务未启动",
            "Agent stopped",
            "バックグラウンド停止中",
            "백그라운드 중지됨",
            "Servicio detenido",
            "Служба остановлена" },
    [STR_AGENT_CLICK_SETUP] =
        { "前往设置管理", "Manage in Settings", "設定で管理", "설정에서 관리", "Configurar en Ajustes", "Настроить" },
    [STR_UNIT_GAMES]    = { "款游戏", "games", "本", "개 게임", "juegos", "игр" },
    [STR_BADGE_ACTIVE]  = { "运行中", "active", "実行中", "실행 중", "activas", "активно" },
    [STR_BADGE_RUNNING] = { "运行中", "Running", "実行中", "실행 중", "En curso", "Запущена" },

    [STR_LIB_TITLE] =
        { "游戏库", "Game Library", "ゲームライブラリ", "게임 라이브러리", "Biblioteca de juegos", "Библиотека игр" },
    [STR_LIB_SEARCH_HINT] =
        { "搜索游戏名称...", "Search games...", "ゲームを検索...", "게임 검색...", "Buscar juegos...", "Поиск игр..." },
    [STR_LIB_RESCAN] = { "重新扫描", "Rescan", "再スキャン", "다시 검색", "Reescanear", "Сканировать" },
    [STR_LIB_OPEN_BACKUP_DIR] =
        { "打开备份目录", "Backup Folder", "保存先を開く", "백업 폴더", "Abrir carpeta", "Папка копий" },
    [STR_LIB_BACKUP_ALL] =
        { "全部备份", "Back Up All", "すべてバックアップ", "모두 백업", "Copiar todo", "Копии всех" },
    [STR_LIB_VIEW_LABEL]     = { "视图:", "View:", "表示:", "보기:", "Vista:", "Вид:" },
    [STR_LIB_VIEW_GRID]      = { "海报网格", "Grid", "ポスター表示", "포스터 보기", "Cuadrícula", "Сетка" },
    [STR_LIB_VIEW_LIST]      = { "列表视图", "List", "リスト表示", "목록 보기", "Lista", "Список" },
    [STR_LIB_SORT_LABEL]     = { "排序:", "Sort:", "並び替え:", "정렬:", "Orden:", "Сортировка:" },
    [STR_LIB_PLATFORM_LABEL] = { "平台:", "Platform:", "プラットフォーム:", "플랫폼:", "Plataforma:", "Платформа:" },
    [STR_LIB_ALL_PLATFORMS]  = { "全部平台", "All Platforms", "すべて", "모든 플랫폼", "Todas", "Все платформы" },
    [STR_LIB_INSTALLED_ONLY] =
        { "仅已安装", "Installed Only", "インストール済のみ", "설치됨만", "Solo instalados", "Только установл." },
    [STR_LIB_BACKUP_NOW] = { "立即备份", "Back Up", "バックアップ", "백업", "Hacer copia", "Копия" },
    [STR_LIB_EXPORT]     = { "导出", "Export", "書出", "내보내기", "Exportar", "Экспорт" },
    [STR_LIB_RESTORE]    = { "还原", "Restore", "復元", "복원", "Restaurar", "Восст." },
    [STR_LIB_NO_GAMES] =
        { "未检测到匹配的游戏存档",
            "No matching game saves found",
            "該当するセーブデータがありません",
            "일치하는 세이브가 없습니다",
            "No se encontraron partidas",
            "Сохранения не найдены" },
    [STR_LIB_SAVE_LBL]    = { "存档", "Save", "セーブ", "세이브", "Partida", "Сохранение" },
    [STR_LIB_UPDATED_LBL] = { "更新于", "Updated", "更新", "수정", "Actualizado", "Обновлено" },
    [STR_LIB_LATEST_BACKUP_LBL] =
        { "最新备份", "Latest backup", "最新バックアップ", "최근 백업", "Última copia", "Посл. копия" },
    [STR_LIB_NONE]            = { "暂无", "None", "なし", "없음", "Ninguna", "Нет" },
    [STR_LIB_DETAIL_SETTINGS] = { "详细设置", "Details", "詳細設定", "상세 설정", "Detalles", "Настройки" },

    [STR_HIST_TITLE] =
        { "版本与还原",
            "Backups & Restore",
            "履歴と復元",
            "기록 및 복원",
            "Historial y restauración",
            "История и восстановление" },
    [STR_HIST_EXPORT_ALL] =
        { "导出全部", "Export All", "全バージョン書出", "전체 내보내기", "Exportar todo", "Экспорт всех" },
    [STR_HIST_UPLOAD_CLOUD] =
        { "上传到云", "Upload to Cloud", "クラウドへ送信", "클라우드 업로드", "Subir a la nube", "Отправить в облако" },
    [STR_HIST_RESTORE_BTN] = { "还原此版本", "Restore", "復元", "복원", "Restaurar", "Восстановить" },
    [STR_HIST_PIN]         = { "固定", "Pin", "固定", "고정", "Fijar", "Закрепить" },
    [STR_HIST_UNPIN]       = { "取消固定", "Unpin", "固定解除", "고정 해제", "Desfijar", "Открепить" },
    [STR_HIST_OPEN_DIR]    = { "打开目录", "Open Folder", "フォルダを開く", "폴더 열기", "Abrir carpeta", "Папка" },
    [STR_HIST_EXPORT_ZIP]  = { "导出 ZIP", "Export ZIP", "書出", "내보내기", "Exportar ZIP", "Экспорт ZIP" },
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

    [STR_CUST_TITLE] =
        { "自定义游戏", "Custom Games", "カスタムゲーム", "사용자 지정 게임", "Juegos propios", "Свои игры" },
    [STR_CUST_EXPORT_CARD] =
        { "数据导出与导入 (.zip / .svb)",
            "Export & Import (.zip / .svb)",
            "データのエクスポート / インポート",
            "내보내기 및 가져오기",
            "Exportar e importar (.zip / .svb)",
            "Экспорт и импорт (.zip / .svb)" },
    [STR_CUST_INC_CONFIG] =
        { "包含应用配置 config.json",
            "Include config.json",
            "アプリ設定を含める",
            "앱 설정 포함",
            "Incluir config.json",
            "Включить config.json" },
    [STR_CUST_EXPORT_ALL_BTN] =
        { "导出备份包", "Export Archive", "バックアップ書出", "백업 내보내기", "Exportar copia", "Экспорт архива" },
    [STR_CUST_IMPORT_BTN] =
        { "导入备份包", "Import Archive", "バックアップ読込", "백업 가져오기", "Importar copia", "Импорт архива" },
    [STR_CUST_ADD_CARD] =
        { "添加自定义游戏存档规则",
            "Add Custom Game Rule",
            "カスタムゲーム規則を追加",
            "사용자 지정 게임 규칙 추가",
            "Añadir regla de juego",
            "Добавить правило игры" },
    [STR_CUST_GAME_NAME] = { "游戏名称", "Game Title", "ゲーム名", "게임 이름", "Nombre del juego", "Название игры" },
    [STR_CUST_PROC_NAME] =
        { "进程名 (Linux/Proton 可执行文件名)",
            "Process Name (executable)",
            "プロセス名 (実行ファイル名)",
            "프로세스 이름 (실행 파일)",
            "Nombre del proceso (ejecutable)",
            "Имя процесса (исполняемый файл)" },
    [STR_CUST_SAVE_PATH] =
        { "存档文件或目录路径",
            "Save File or Directory Path",
            "セーブデータのパス",
            "세이브 파일/폴더 경로",
            "Ruta de la partida",
            "Путь к сохранениям" },
    [STR_CUST_BROWSE_DIR]  = { "选文件夹", "Folder", "フォルダ", "폴더", "Carpeta", "Папка" },
    [STR_CUST_BROWSE_FILE] = { "选文件", "File", "ファイル", "파일", "Archivo", "Файл" },
    [STR_CUST_SAVE_BTN]    = { "保存自定义游戏", "Save Rule", "保存", "저장", "Guardar", "Сохранить" },
    [STR_CUST_LIST_TITLE] =
        { "已添加的自定义游戏",
            "Saved Custom Games",
            "登録済みカスタムゲーム",
            "등록된 사용자 지정 게임",
            "Juegos propios guardados",
            "Сохранённые игры" },
    [STR_CUST_EMPTY_HINT] =
        { "还没有自定义游戏规则。",
            "No custom game rules yet.",
            "カスタムゲーム規則はまだありません。",
            "등록된 사용자 지정 게임이 없습니다.",
            "Aún no hay reglas propias.",
            "Своих правил пока нет." },

    [STR_CLOUD_TITLE] =
        { "云同步",
            "Cloud Sync",
            "クラウド同期",
            "클라우드 동기화",
            "Sincronización en la nube",
            "Облачная синхронизация" },
    [STR_CLOUD_MODE_UPLOAD] =
        { "仅上传", "Upload Only", "アップロードのみ", "업로드만", "Solo subir", "Только отправка" },
    [STR_CLOUD_MODE_DOWNLOAD] =
        { "仅下载", "Download Only", "ダウンロードのみ", "다운로드 전용", "Solo descarga", "Только загрузка" },
    [STR_CLOUD_MODE_BIDIR] =
        { "双向同步", "Two-way Sync", "双方向同期", "양방향 동기화", "Bidireccional", "Двусторонняя" },
    [STR_CLOUD_UPLOAD_ALL] =
        { "立即上传", "Upload Now", "今すぐアップロード", "지금 업로드", "Subir ahora", "Отправить сейчас" },
    [STR_CLOUD_DOWNLOAD_ALL] =
        { "立即下载", "Download Now", "今すぐダウンロード", "지금 다운로드", "Descargar ahora", "Скачать сейчас" },
    [STR_CLOUD_SYNC_ALL] = { "立即同步", "Sync Now", "今すぐ同期", "지금 동기화", "Sincronizar", "Синхронизировать" },
    [STR_CLOUD_BIDIR_NEWEST_HINT] =
        { "按游戏进度的修改时间同步，云端更新时先保存本地快照再还原。",
            "Newer progress wins. A local snapshot is saved before restoring a newer cloud save.",
            "双方向同期はタイムスタンプを自動比較し、最新のセーブを優先します",
            "양방향 동기화는 타임스탬프를 자동 비교하여 최신 세이브를 우선합니다",
            "La sincronización bidireccional compara fechas y prioriza la partida más reciente",
            "Двусторонняя синхронизация сравнивает время и выбирает новейшее сохранение" },
    [STR_CLOUD_HERO_ALL_OK] =
        { "云同步就绪", "Cloud Ready", "クラウド準備完了", "클라우드 준비됨", "Nube lista", "Облако готово" },
    [STR_CLOUD_HERO_DISABLED] =
        { "尚未启用云端存储",
            "No Cloud Provider Enabled",
            "クラウド未設定",
            "클라우드 미사용",
            "Sin nube activa",
            "Облако не включено" },
    [STR_CLOUD_PROVIDERS_HEADING] =
        { "存储位置 (按优先顺序)",
            "Storage Providers (Ordered)",
            "保存先 (優先順)",
            "저장 위치 (우선순위)",
            "Proveedores (en orden)",
            "Хранилища (по приоритету)" },
    [STR_CLOUD_STATUS_LOCAL_APP] =
        { "本地同步 / 挂载目录",
            "Local / Mounted Folder",
            "ローカル / マウントフォルダ",
            "로컬 / 마운트 폴더",
            "Carpeta local / montada",
            "Локальная / смонтированная папка" },
    [STR_CLOUD_STATUS_CONFIGURED] = { "已配置", "Configured", "設定済み", "설정됨", "Configurado", "Настроено" },
    [STR_CLOUD_STATUS_DISABLED]   = { "已停用", "Disabled", "無効", "비활성", "Desactivado", "Отключено" },
    [STR_CLOUD_STATUS_NOT_SETUP]  = { "未设置", "Not Set Up", "未設定", "미설정", "Sin configurar", "Не настроено" },
    [STR_CLOUD_OPEN_FOLDER] =
        { "打开同步目录", "Open Folder", "フォルダを開く", "폴더 열기", "Abrir carpeta", "Открыть папку" },
    [STR_CLOUD_BIND_LOCAL] =
        { "选择同步目录", "Select Folder", "フォルダ選択", "폴더 선택", "Seleccionar carpeta", "Выбрать папку" },
    [STR_CLOUD_TEST_CONN]    = { "测试连接", "Test", "接続テスト", "연결 테스트", "Probar", "Проверить" },
    [STR_CLOUD_UPLOAD_NOW]   = { "立即上传", "Upload", "アップロード", "업로드", "Subir", "Отправить" },
    [STR_CLOUD_DOWNLOAD_NOW] = { "立即下载", "Download", "ダウンロード", "다운로드", "Descargar", "Скачать" },
    [STR_CLOUD_SYNC_NOW]     = { "立即同步", "Sync", "同期", "동기화", "Sincronizar", "Синхр." },
    [STR_CLOUD_SAVE_BTN]     = { "保存配置", "Save", "保存", "저장", "Guardar", "Сохранить" },
    [STR_CLOUD_WD_URL_LBL] =
        { "服务器地址 (URL)", "Server URL", "サーバー URL", "서버 주소 (URL)", "URL del servidor", "URL сервера" },
    [STR_CLOUD_WD_USER_LBL] = { "用户名", "Username", "ユーザー名", "사용자 이름", "Usuario", "Пользователь" },
    [STR_CLOUD_WD_PASS_LBL] =
        { "密码 / 应用专用密码",
            "Password",
            "パスワード / アプリパスワード",
            "비밀번호 / 앱 비밀번호",
            "Contraseña",
            "Пароль" },

    [STR_SCHED_TITLE] =
        { "定时 / 定点备份",
            "Scheduled Backup & Sync",
            "定時・指定時刻同期",
            "예약 / 정각 동기화",
            "Copia programada",
            "По расписанию" },
    [STR_SCHED_RUN_NOW] = { "立即执行", "Run Now", "今すぐ実行", "지금 실행", "Ejecutar", "Запустить" },
    [STR_SCHED_BY_INTERVAL] =
        { "按间隔 (分钟)", "Interval (min)", "一定間隔 (分)", "간격별 (분)", "Intervalo (min)", "Интервал (мин)" },
    [STR_SCHED_DAILY_AT] = { "每日定点", "Daily Time", "毎日指定時刻", "매일 정각", "Hora diaria", "Ежедневно" },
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
    [STR_SCHED_ACT_CLOUD_DL] =
        { "仅下载云端存档",
            "Download cloud saves only",
            "クラウドからダウンロードのみ",
            "클라우드 세이브 다운로드만",
            "Solo descargar de la nube",
            "Только загрузка из облака" },

    [STR_LOG_TITLE] =
        { "运行日志 (~/GameSaver/logs)",
            "Activity Logs (~/GameSaver/logs)",
            "動作ログ (~/GameSaver/logs)",
            "실행 로그 (~/GameSaver/logs)",
            "Registro de actividad (~/GameSaver/logs)",
            "Журнал событий (~/GameSaver/logs)" },
    [STR_LOG_FILTER_ALL]  = { "全部日志", "All", "すべて", "전체", "Todos", "Все" },
    [STR_LOG_FILTER_INFO] = { "仅信息", "Info", "情報のみ", "정보만", "Info", "Инфо" },
    [STR_LOG_FILTER_WARN] = { "仅警告", "Warnings", "警告のみ", "경고만", "Avisos", "Предупр." },
    [STR_LOG_FILTER_ERR]  = { "仅错误", "Errors", "エラーのみ", "오류만", "Errores", "Ошибки" },
    [STR_LOG_REFRESH]     = { "刷新", "Refresh", "更新", "새로고침", "Actualizar", "Обновить" },
    [STR_LOG_CLEAR]       = { "清空日志", "Clear", "ログ削除", "로그 지우기", "Limpiar", "Очистить" },
    [STR_LOG_EMPTY] =
        { "暂无运行日志。",
            "No activity logs yet.",
            "ログはまだありません。",
            "실행 로그가 없습니다.",
            "Aún no hay registros.",
            "Записей пока нет." },

    [STR_SET_TITLE] = { "设置", "Settings", "設定", "설정", "Ajustes", "Настройки" },
    [STR_SET_AGENT_CARD] =
        { "后台守护服务 (GameSaver / gs)",
            "Background Service (GameSaver / gs)",
            "バックグラウンドサービス (GameSaver / gs)",
            "백그라운드 서비스 (GameSaver / gs)",
            "Servicio en segundo plano (GameSaver / gs)",
            "Фоновая служба (GameSaver / gs)" },
    [STR_SET_AGENT_STOP] =
        { "停止后台服务", "Stop Service", "サービス停止", "서비스 중지", "Detener servicio", "Остановить" },
    [STR_SET_AGENT_START] =
        { "启动后台服务", "Start Service", "サービス開始", "서비스 시작", "Iniciar servicio", "Запустить" },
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
            "Local Backup Directory",
            "ローカル保存先フォルダ",
            "로컬 백업 저장 폴더",
            "Carpeta de copias locales",
            "Папка локальных копий" },
    [STR_SET_AUTOSTART] =
        { "登录桌面时自启动后台服务 (gs)",
            "Autostart gs background service on login",
            "ログイン時に gs サービスを自動起動",
            "로그인 시 gs 백그라운드 서비스 자동 실행",
            "Iniciar servicio gs automáticamente",
            "Автозапуск службы gs при входе" },
    [STR_SET_AUTO_SYNC] =
        { "创建新备份后按所选模式自动同步",
            "Sync new backups using the selected mode",
            "新規バックアップ後に選択したモードで同期",
            "새 백업 후 선택한 방식으로 동기화",
            "Sincronizar tras la copia en el modo elegido",
            "После копирования синхронизировать в выбранном режиме" },
    [STR_SET_ALL_ACCOUNTS] =
        { "备份同一游戏的所有账号存档",
            "Back up all Steam accounts",
            "全アカウントのセーブを対象",
            "모든 플랫폼 계정 백업",
            "Copiar todas las cuentas",
            "Копии всех аккаунтов" },
    [STR_SET_MAX_BACKUPS] =
        { "每款游戏保留版本数 (不含固定):",
            "Max unpinned versions per game:",
            "ゲーム毎の保持数 (固定除く):",
            "게임당 보관 수 (고정 제외):",
            "Versiones por juego:",
            "Версий на игру:" },
    [STR_SET_LOG_DAYS] =
        { "日志保留天数",
            "Log retention (days)",
            "ログ保持日数",
            "로그 보관 기간(일)",
            "Días de registro",
            "Хранить журналы (дней)" },
    [STR_SET_LOG_MB] =
        { "日志空间上限（MB）",
            "Log storage limit (MB)",
            "ログ容量上限 (MB)",
            "로그 크기 제한(MB)",
            "Tamaño de registro (MB)",
            "Лимит журналов (МБ)" },
    [STR_SET_LOCAL_JOBS] =
        { "本地备份并发数",
            "Parallel local backups",
            "同時バックアップ数",
            "동시 백업 수",
            "Copias locales en paralelo",
            "Одновременные копии" },
    [STR_SET_UPLOAD_JOBS] =
        { "并行上传数",
            "Parallel uploads",
            "同時アップロード数",
            "동시 업로드 수",
            "Subidas en paralelo",
            "Одновременные отправки" },
    [STR_SET_DOWNLOAD_JOBS] =
        { "并行下载数",
            "Parallel downloads",
            "同時ダウンロード数",
            "동시 다운로드 수",
            "Descargas en paralelo",
            "Одновременные загрузки" },
    [STR_DB_UPDATE] =
        { "更新游戏库",
            "Update game database",
            "ゲームデータベースを更新",
            "게임 DB 업데이트",
            "Actualizar base de datos",
            "Обновить базу игр" },
    [STR_DB_BUSY] =
        { "正在更新游戏库…", "Updating game database…", "更新中…", "업데이트 중…", "Actualizando…", "Обновление…" },
    [STR_DB_DONE] =
        { "游戏库已更新，共 %zu 款游戏，已合并 %zu 条重复记录",
            "Updated %zu games, merged %zu duplicates",
            "ゲーム %zu 件、重複 %zu 件を統合",
            "게임 %zu개, 중복 %zu개 병합",
            "%zu juegos, %zu duplicados fusionados",
            "Игр в базе %zu, объединено %zu дублей" },
    [STR_SAVE_FAIL] =
        { "保存设置失败",
            "Could not save settings",
            "設定を保存できません",
            "설정을 저장할 수 없습니다",
            "No se pudo guardar",
            "Не удалось сохранить настройки" },
    [STR_SETTINGS_SAVED] =
        { "设置已保存",
            "Settings saved",
            "設定を保存しました",
            "설정을 저장했습니다",
            "Ajustes guardados",
            "Настройки сохранены" },
    [STR_SCHEDULE_READY] =
        { "计划任务已提交至后台",
            "Sent to the background service",
            "バックグラウンド処理を開始",
            "백그라운드에 요청됨",
            "Solicitud enviada al servicio",
            "Задача передана службе" },
    [STR_SCHEDULE_FAILED] =
        { "未能连接后台服务，请在设置中启动 gs",
            "Start gs in Settings to run scheduled tasks",
            "設定で gs を起動してください",
            "설정에서 gs를 시작하세요",
            "Inicia gs en Ajustes",
            "Запустите gs в настройках" },
    [STR_SCHEDULE_ON] =
        { "启用定时任务（后台服务 gs）",
            "Schedule with the gs service",
            "gs で定期実行",
            "gs 예약 실행",
            "Programar con gs",
            "Расписание службы gs" },
    [STR_CLOUD_DONE_F] =
        { "同步完成，已上传 %d 个版本，下载 %d 个版本",
            "Sync complete. Uploaded %d, downloaded %d.",
            "同期完了。送信 %d 件、受信 %d 件",
            "동기화 완료. 업로드 %d건, 다운로드 %d건",
            "Sincronización completa. Subidos %d, descargados %d.",
            "Готово. Отправлено %d, скачано %d." },
    [STR_SCANNED_F] =
        { "已检测到 %zu 款游戏，游戏库共 %zu 款",
            "Detected %zu games out of %zu",
            "検出 %zu 件、全 %zu 件",
            "감지한 게임 %zu개, 총 %zu개",
            "Detectados %zu de %zu juegos",
            "Найдено %zu игр из %zu" },
    [STR_LIB_POSTERS] =
        { "下载封面", "Fetch covers", "カバー取得", "표지 받기", "Descargar carátulas", "Загрузить обложки" },
    [STR_HIST_VERIFY] = { "校验", "Verify", "検証", "검증", "Verificar", "Проверить" },
    [STR_LIB_ASC]     = { "名称 A–Z", "Name A–Z", "名前 A–Z", "이름 A–Z", "Nombre A–Z", "Имя А–Я" },
    [STR_LIB_DESC]    = { "名称 Z–A", "Name Z–A", "名前 Z–A", "이름 Z–A", "Nombre Z–A", "Имя Я–А" },
    [STR_CLOUD_DOWNLOAD_HINT] =
        { "下载缺失的备份到版本列表，保留当前游戏进度。",
            "Download missing backups to history and keep current progress.",
            "未取得のバックアップを履歴に追加し、現在の進行状況を保持します。",
            "누락된 백업을 내려받고 현재 진행 상태를 유지합니다.",
            "Descarga copias pendientes sin cambiar la partida actual.",
            "Скачивает недостающие копии без изменения текущего прогресса." },
    [STR_LIB_BACKUP_OK] = { "已备份", "Backed up", "バックアップ完了", "백업 완료", "Copia guardada", "Копия создана" },
    [STR_LIB_UNCHANGED] = { "进度无变化", "Unchanged", "変更なし", "변경 없음", "Sin cambios", "Без изменений" },
    [STR_CLOUD_DIR] =
        { "本地同步或挂载目录",
            "Local sync or mount folder",
            "同期またはマウント先",
            "동기화 또는 마운트 폴더",
            "Carpeta local o montada",
            "Папка синхронизации или точка монтирования" },
    [STR_CLOUD_UPLOAD_HINT] =
        { "仅上传本地已有的备份，保留云端现有版本。",
            "Upload local backups and retain existing cloud versions.",
            "ローカルのバックアップを送信し、既存のクラウド版を保持します。",
            "로컬 백업을 업로드하고 기존 클라우드 버전은 유지합니다.",
            "Sube copias locales y conserva las versiones de la nube.",
            "Загружает локальные копии, сохраняя версии в облаке." },
    [STR_SET_ABOUT_CARD] =
        { "关于 GameSaver Linux v" SV_APP_VERSION,
            "About GameSaver Linux v" SV_APP_VERSION,
            "GameSaver Linux v" SV_APP_VERSION " について",
            "GameSaver Linux v" SV_APP_VERSION " 정보",
            "Acerca de GameSaver Linux v" SV_APP_VERSION,
            "О GameSaver Linux v" SV_APP_VERSION },
    [STR_SET_ACTIVE_NONE] =
        { "当前无运行游戏",
            "No game running",
            "実行中のゲームなし",
            "실행 중인 게임 없음",
            "Ningún juego en ejecución",
            "Нет запущенных игр" },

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
        { "关闭后，后台服务 gs 不再自动备份这款游戏。",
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
            "현재 로컬 세이브가 선택한 백업보다 최신입니다. 계속하면 최신 진행도를 덮어씁니다。",
            "Tu partida local actual es más reciente que esta copia. Restaurar sobrescribirá el progreso.",
            "Текущее локальное сохранение новее выбранной копии. Восстановление перезапишет прогресс." },
    [STR_MIXED_SAVE] = { "混合档", "Mixed save", "混合セーブ", "혼합 저장", "Partida mixta", "Смешанное сохранение" },
    [STR_MIXED_RESTORE] =
        { "进度和设置可能保存在同一文件中。内容变化时会整份备份，只能手动还原。还原可能同时覆盖本机设置。",
            "Progress and preferences may share a file. Each change is backed up in full. Manual restore may also "
            "replace local preferences.",
            "進行状況と設定が同じファイルに含まれる場合があります。変更時は全体を保存します。手動でのみ復元でき、設定も"
            "上書きされることがあります。",
            "진행 상황과 설정이 같은 파일에 저장될 수 있습니다. 변경 시 전체를 백업합니다. 수동 복원만 가능하며 설정도 "
            "덮어쓸 수 있습니다.",
            "La partida y los ajustes pueden compartir un archivo. Los cambios se guardan íntegros. La restauración es "
            "manual y puede sobrescribir los ajustes.",
            "Прогресс и настройки могут храниться в одном файле. При изменениях он сохраняется целиком. Восстановление "
            "выполняется вручную и может заменить настройки." },
    [STR_MODAL_RESTORE_BODY] =
        { "还原前会将当前存档保存在本地 PreRestore 目录中。",
            "A local PreRestore safety snapshot will be created automatically before replacement.",
            "復元前に PreRestore 保護スナップショットを自動作成します。",
            "복원 전 PreRestore 로컬 보호 스냅샷을 자동 생성합니다.",
            "Se creará automáticamente una copia PreRestore de seguridad antes de reemplazar.",
            "Перед заменой автоматически создаётся защитный снимок PreRestore." },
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
        { "确定永久删除备份版本 %s 吗？此操作不可撤销。",
            "Delete backup version %s? This action cannot be undone.",
            "バックアップ %s を削除しますか？",
            "백업 버전 %s 항목을 삭제하시겠습니까?",
            "¿Eliminar la versión de copia %s?",
            "Удалить версию копии %s?" },
    [STR_MODAL_DELETE_BTN] = { "确认删除", "Delete", "削除", "삭제", "Eliminar", "Удалить" },
    [STR_MODAL_CLEAR_LOGS_TITLE] =
        { "清空日志", "Clear Activity Logs", "ログの消去", "로그 지우기", "Limpiar registros", "Очистить журнал" },
    [STR_MODAL_CLEAR_LOGS_BODY] = {
        "确定清空当前运行日志文件吗？",
        "Are you sure you want to clear the current activity log file?",
        "現在のログファイルを消去しますか？",
        "현재 로그 파일을 비우시겠습니까?",
        "¿Seguro que deseas vaciar el archivo de registro actual?",
        "Вы уверены, что хотите очистить текущий файл журнала?"
    },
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
