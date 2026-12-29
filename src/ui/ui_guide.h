#pragma once

#include "sv_i18n.h"

enum { GUIDE_PAGES = 6 };

typedef struct GuidePage
{
    const char* section;
    const char* title;
    struct { const char *action, *detail; } rows[ 3 ];
} GuidePage;

typedef struct GuideText
{
    const char *title, *skip, *previous, *next, *finish;
    GuidePage pages[ GUIDE_PAGES ];
} GuideText;

static const GuideText guide_text[ SV_LANG_COUNT ] = {
    [ SV_LANG_ZH_CN ] = {
        "使用引导", "跳过引导", "上一步", "下一步", "完成",
        {
            { "找到存档", "在游戏库里找到存档", {
                { "先在游戏里存一次档", "保存进度后退出游戏。进度只存在游戏服务器上时，本机没有可以备份的文件。" },
                { "回到「游戏库」", "点「重新扫描」，搜索游戏名。点游戏卡片上的「详细设置」，核对存档位置。" },
                { "还是找不到？", "打开「自定义游戏」，选择游戏的启动程序和存档文件夹。保存后重新扫描。" },
            } },
            { "手动备份", "备份第一份游戏进度", {
                { "点「立即备份」", "在「游戏库」找到刚玩过的游戏，点「立即备份」。只用本机备份也可以，不需要登录云盘。" },
                { "检查刚存的版本", "点海报或列表行，进入这款游戏的「版本与还原」。核对时间和大小，想长期保留就点「固定」。" },
                { "分清存档和设置", "独立的画质、按键设置会跳过。进度和设置写在同一个文件里时，会一起保留。" },
            } },
            { "自动备份", "退出游戏时自动备份", {
                { "检查后台服务", "打开「设置」。如果服务未运行，点「启动后台服务」。想随 Windows 启动，打开「开机自启动后台服务」。" },
                { "选择要监控的游戏", "在「详细设置」里打开「退出游戏时后台自动备份」。备份时机可以在「云同步 → 自动备份策略」里调整。" },
                { "确认进度有变化", "玩一会儿，存档并正常退出。稍等片刻，在「版本与还原」查看新版本。只改独立设置不会新增备份。" },
            } },
            { "还原进度", "回到之前的进度", {
                { "先退出游戏", "如果当前进度也想保留，先在「游戏库」点一次「立即备份」，再去找旧版本。" },
                { "选对时间和版本", "打开「版本与还原」，选择游戏。核对日期、时间和大小，点「还原」，再点「确认还原」。" },
                { "重新进游戏检查", "还原会替换当前进度。遇到平台云存档冲突时，先核对两边的时间，避免覆盖刚还原的存档。" },
            } },
            { "云端同步", "换台电脑接着玩", {
                { "在原电脑上传", "在「云同步」连接云盘，选「仅上传」，点「立即上传」。等上传完成，再到另一台电脑操作。" },
                { "在新电脑下载", "连接同一云盘和目录，选「仅下载」，点「立即下载」。下载后，去「版本与还原」选一份还原。" },
                { "什么时候用双向同步？", "两台电脑都能识别存档、又想自动同步最新进度时再开启。较新的云端进度可能替换本机进度。" },
            } },
            { "WebDAV", "连接自己的 WebDAV", {
                { "已有账号", "在「云同步」打开 WebDAV，填写服务器地址、账号和密码。坚果云要在「安全选项」里生成应用密码。" },
                { "想自己部署", "点「自行部署」，在自己的 Linux 服务器上运行独立安装包。回到客户端，点「粘贴配对链接」。" },
                { "验证后再传", "手动填写后点「测试并保存」。换服务器要重新填账号密码。想同时用多个云盘，先开启「多云备份」。" },
            } },
        }
    },
    [ SV_LANG_EN ] = {
        "Getting started", "Skip guide", "Back", "Next", "Finish",
        {
            { "Find your saves", "Find a local save", {
                { "Save once in the game", "Save your progress and exit. Games that keep all progress on their servers have no local files to back up." },
                { "Check the Library", "Choose Rescan, then search for your game. Open its details to check the detected save location." },
                { "Still missing?", "In Custom games, select the game executable and its save folder. Save the entry and rescan." },
            } },
            { "Back up", "Make your first backup", {
                { "Choose Back up", "Find your game in the Library and select Back up. You can keep backups locally without a cloud account." },
                { "Check the result", "Click the cover or row to open History. Check the backup time and size. Pin it to keep it." },
                { "What gets saved?", "Separate preferences are skipped. A file that stores both progress and settings is kept intact." },
            } },
            { "Auto backup", "Back up when a game closes", {
                { "Check the service", "In Settings, start the background service if needed. Turn on automatic startup to run it with Windows." },
                { "Choose your games", "Enable backup on exit in the game details. Choose when to back up under the automatic backup policy in Cloud Sync." },
                { "Check for a new version", "Make progress, save and exit normally. Check History after a moment. Changing separate settings alone adds no version." },
            } },
            { "Restore", "Return to a previous save", {
                { "Close the game first", "If you also want to keep the current progress, back it up from the Library before you restore." },
                { "Choose a version", "Select your game in History, check the date, time and size, then select Restore and confirm." },
                { "Check in the game", "Restoring replaces current progress. If a launcher reports a cloud conflict, check both timestamps before choosing a copy." },
            } },
            { "Cloud sync", "Continue on another PC", {
                { "Upload on the original PC", "Connect a provider under Cloud Sync, choose Upload only and upload now. Wait for the transfer to finish." },
                { "Download on the new PC", "Use the same account and folder. Choose Download only. Open History and restore the version you downloaded." },
                { "When to use two-way sync", "Use it when both PCs detect the save and you want the newest progress. A newer cloud copy can replace local progress." },
            } },
            { "WebDAV", "Connect a WebDAV server", {
                { "Use an existing account", "Enable WebDAV in Cloud Sync. Enter the URL and credentials. Nutstore needs an app password from Security settings." },
                { "Host your own server", "Choose Self-host and run the standalone package on your Linux server. In the client, select Paste pairing link." },
                { "Verify before uploading", "For manual setup, choose Test & save. Enter new credentials when switching servers. Enable multi-cloud first to keep other providers." },
            } },
        }
    },
    [ SV_LANG_JA ] = {
        "使い方ガイド", "スキップ", "戻る", "次へ", "完了",
        {
            { "セーブを探す", "セーブデータを見つける", {
                { "ゲーム内で一度セーブ", "進行状況を保存してゲームを終了します。サーバーだけに保存される進行状況は対象外です。" },
                { "ライブラリを確認", "「再スキャン」を押してゲーム名を検索し、詳細画面でセーブ先を確認します。" },
                { "見つからない場合", "カスタムゲームで実行ファイルとセーブフォルダーを指定し、保存後に再スキャンします。" },
            } },
            { "手動バックアップ", "最初のバックアップを作る", {
                { "バックアップを実行", "ライブラリでゲームを選び「バックアップ」を押します。ローカル保存にクラウドの登録は不要です。" },
                { "バージョンを確認", "表紙か一覧の行をクリックして「履歴と復元」を開き、日時とサイズを確認します。残す場合は「固定」を押します。" },
                { "保存の対象", "独立した設定ファイルは除外されます。進行状況と設定が同じファイルなら、両方が保存されます。" },
            } },
            { "自動保存", "ゲーム終了時にバックアップ", {
                { "サービスを確認", "設定でバックグラウンドサービスを開始します。必要に応じて Windows 起動時の自動開始も有効にします。" },
                { "対象を選択", "ゲームの詳細で終了時バックアップを有効にし、クラウド同期の自動バックアップ設定でタイミングを選びます。" },
                { "変更を確認", "進行状況を保存してゲームを終了し、少し待ってから履歴を確認します。独立した設定の変更だけなら追加されません。" },
            } },
            { "復元", "以前の状態に戻す", {
                { "ゲームを終了", "今の進行状況も残したい場合は、先にライブラリでバックアップします。" },
                { "バージョンを選択", "「履歴と復元」でゲームを選択し、日時とサイズを確認してから「復元」を押して確定します。" },
                { "ゲーム内で確認", "復元すると今のセーブが置き換わります。クラウドと競合した場合は両方の時刻を確認します。" },
            } },
            { "クラウド同期", "別の PC で続きを遊ぶ", {
                { "元の PC で送信", "クラウド同期でアカウントを接続し、アップロードのみを選んで完了まで待ちます。" },
                { "新しい PC で取得", "同じアカウントとフォルダーでダウンロードのみを選び、履歴から取得したバージョンを復元します。" },
                { "双方向同期", "両方の PC でセーブを認識できる場合に使います。新しいクラウド版がローカルの進行状況を置き換える場合があります。" },
            } },
            { "WebDAV", "WebDAV に接続", {
                { "既存アカウント", "クラウド同期で WebDAV を有効にし、URL と認証情報を入力します。Nutstore は専用アプリパスワードが必要です。" },
                { "自分でホストする場合", "Linux サーバーで単体インストーラーを実行し、発行されたペアリングリンクをクライアントに貼り付けます。" },
                { "接続を確認", "手動設定はテストして保存します。別のサーバーでは再入力が必要です。複数のクラウドを使う場合は先に有効にします。" },
            } },
        }
    },
    [ SV_LANG_KO ] = {
        "시작 안내", "건너뛰기", "이전", "다음", "완료",
        {
            { "저장 파일 찾기", "게임 저장 파일 찾기", {
                { "게임에서 한 번 저장", "게임을 저장하고 종료하세요. 서버에만 저장되는 진행 상황은 이 PC에서 백업할 수 없습니다." },
                { "라이브러리 확인", "다시 검색을 누르고 게임 이름으로 찾으세요. 상세 화면에서 저장 경로를 확인하세요." },
                { "게임이 없나요?", "사용자 지정 게임에서 실행 파일과 저장 폴더를 지정하세요. 저장 후 다시 검색하세요." },
            } },
            { "수동 백업", "첫 번째 백업 만들기", {
                { "백업 실행", "라이브러리에서 게임을 찾아 백업을 누르세요. 로컬 백업은 클라우드 계정 없이도 가능합니다." },
                { "결과 확인", "표지나 목록의 행을 눌러 기록 및 복원을 여세요. 시간과 크기를 확인하고 계속 보관할 버전은 고정하세요." },
                { "백업 대상", "별도 설정 파일은 제외됩니다. 진행 상황과 설정이 같은 파일에 있으면 함께 보관합니다." },
            } },
            { "자동 백업", "게임 종료 시 자동 백업", {
                { "서비스 확인", "설정에서 백그라운드 서비스를 시작하세요. Windows와 함께 시작하려면 자동 시작을 켜세요." },
                { "게임 선택", "게임 상세 화면에서 종료 시 백업을 켜고 클라우드 동기화의 자동 백업 정책에서 시점을 선택하세요." },
                { "변경 확인", "게임을 저장하고 정상 종료한 뒤 기록을 확인하세요. 별도 설정만 바꾸면 새 버전이 생기지 않습니다." },
            } },
            { "복원", "이전 진행 상황으로 복원", {
                { "게임 종료", "현재 진행 상황도 보관하려면 라이브러리에서 먼저 백업하세요." },
                { "버전 선택", "기록 및 복원에서 게임을 고르세요. 날짜와 시간, 크기를 확인하고 복원한 후 확인을 누르세요." },
                { "게임에서 확인", "복원은 현재 진행 상황을 덮어씁니다. 클라우드 충돌이 발생하면 두 파일의 시간을 먼저 확인하세요." },
            } },
            { "클라우드 동기화", "다른 PC에서 이어서 하기", {
                { "원래 PC에서 업로드", "클라우드 계정을 연결하고 업로드 전용으로 실행하세요. 전송이 끝날 때까지 기다리세요." },
                { "새 PC에서 다운로드", "동일한 계정과 폴더를 사용하세요. 다운로드 전용으로 받은 후 기록에서 해당 버전을 복원하세요." },
                { "양방향 동기화", "두 PC에서 저장 파일을 찾을 수 있을 때 사용하세요. 더 최신인 클라우드 버전이 로컬 진행 상황을 덮어쓸 수 있습니다." },
            } },
            { "WebDAV", "WebDAV 연결", {
                { "기존 계정", "WebDAV를 켜고 주소와 계정, 암호를 입력하세요. Nutstore는 보안 설정에서 발급한 앱 암호가 필요합니다." },
                { "직접 호스팅", "Linux 서버에서 별도 패키지를 실행하고 클라이언트에 페어링 링크를 붙여넣으세요." },
                { "전송 전 확인", "수동 입력 후 테스트하고 저장하세요. 서버를 바꾸면 다시 입력해야 합니다. 여러 클라우드를 쓰려면 먼저 다중 백업을 켜세요." },
            } },
        }
    },
    [ SV_LANG_ES ] = {
        "Primeros pasos", "Omitir", "Atrás", "Siguiente", "Finalizar",
        {
            { "Buscar partidas", "Encuentra tu partida local", {
                { "Guarda la partida y sal del juego", "Si el juego solo guarda el progreso en sus servidores, no hay archivos locales que copiar." },
                { "Revisa la biblioteca", "Pulsa Reescanear, busca el nombre del juego y comprueba la carpeta de guardado en la ficha." },
                { "¿No aparece?", "Añade el ejecutable y la carpeta de guardado en juegos personalizados. Guarda y vuelve a escanear." },
            } },
            { "Crear una copia", "Haz tu primera copia", {
                { "Pulsa Hacer copia", "Busca el juego en la biblioteca. Para crear una copia local no necesitas una cuenta en la nube." },
                { "Comprueba la copia", "Pulsa la portada o la fila para abrir el Historial. Revisa la hora y el tamaño. Pulsa Fijar para conservar la copia." },
                { "Qué se guarda", "Se omiten los archivos de ajustes independientes. Si progreso y ajustes comparten un archivo, se conserva entero." },
            } },
            { "Automatizar", "Copia al salir del juego", {
                { "Revisa el servicio", "Inicia el servicio en segundo plano desde Ajustes. Activa el inicio automático para que arranque con Windows." },
                { "Elige los juegos", "Activa la copia al salir en la ficha del juego y elige cuándo hacerla en la política de copias de la nube." },
                { "Verifica los cambios", "Avanza, guarda y sal. Revisa el historial tras unos segundos. Cambiar solo ajustes independientes no crea otra copia." },
            } },
            { "Restaurar", "Vuelve a una partida anterior", {
                { "Cierra el juego", "Para conservar también tu progreso actual, haz primero una copia en la biblioteca." },
                { "Elige una versión", "En Historial, elige el juego y comprueba la fecha, la hora y el tamaño. Pulsa Restaurar y confirma." },
                { "Abre el juego", "La restauración sustituye el progreso actual. Si hay un conflicto con la nube, compara las fechas antes de elegir." },
            } },
            { "Sincronizar", "Sigue jugando en otro equipo", {
                { "Sube desde el primer equipo", "Conecta la nube, elige solo subida e inicia la transferencia. Espera a que termine." },
                { "Descarga en el segundo equipo", "Usa la misma cuenta y carpeta, elige solo descarga y restaura la versión desde Historial." },
                { "Sincronización bidireccional", "Úsala si ambos equipos detectan el juego. Una partida más reciente de la nube puede sustituir el progreso local." },
            } },
            { "WebDAV", "Conecta un servidor WebDAV", {
                { "Cuenta existente", "Activa WebDAV e introduce la URL y tus datos. Nutstore requiere una contraseña de aplicación generada en Seguridad." },
                { "Servidor propio", "Ejecuta el paquete independiente en tu servidor Linux y pega el enlace de emparejamiento en el cliente." },
                { "Antes de transferir", "Prueba y guarda la conexión. Al cambiar de servidor, introduce los nuevos datos. Activa antes la copia múltiple para conservar otras nubes." },
            } },
        }
    },
    [ SV_LANG_RU ] = {
        "Начало работы", "Пропустить", "Назад", "Далее", "Готово",
        {
            { "Поиск файлов", "Найдите сохранение", {
                { "Сохранитесь и выйдите из игры", "Если прогресс хранится только на сервере игры, на компьютере нет файлов для копирования." },
                { "Проверьте библиотеку", "Нажмите «Сканировать», найдите игру по названию и проверьте путь к сохранениям в её карточке." },
                { "Игры нет в списке?", "Добавьте игру вручную. Укажите исполняемый файл и папку сохранений, затем повторите сканирование." },
            } },
            { "Копирование", "Создайте первую копию", {
                { "Нажмите «Копия»", "Найдите игру в библиотеке. Для локального копирования учётная запись в облаке не нужна." },
                { "Проверьте результат", "Нажмите на обложку или строку игры. В истории проверьте время и размер копии. Чтобы сохранить её, нажмите «Закрепить»." },
                { "Что попадёт в копию", "Отдельные файлы настроек пропускаются. Если прогресс и настройки в одном файле, он сохраняется целиком." },
            } },
            { "Автокопия", "Копия при выходе из игры", {
                { "Проверьте службу", "Запустите фоновую службу в настройках. При желании включите её автозапуск вместе с Windows." },
                { "Выберите игры", "Включите копирование при выходе в карточке игры. Задайте время копирования в настройках облачной синхронизации." },
                { "Проверьте изменения", "Сохранитесь, выйдите и проверьте историю. Изменение отдельных настроек не создаёт новую версию." },
            } },
            { "Восстановление", "Вернитесь к прошлой версии", {
                { "Закройте игру", "Чтобы оставить и текущий прогресс, сначала создайте копию в библиотеке." },
                { "Выберите версию", "В истории выберите игру, проверьте дату, время и размер. Нажмите «Восстановить» и подтвердите." },
                { "Откройте игру", "Текущий прогресс будет заменён. При конфликте с облачным сохранением сравните время обеих версий." },
            } },
            { "Синхронизация", "Продолжите на другом ПК", {
                { "Отправьте с первого ПК", "Подключите облако, выберите только отправку и дождитесь завершения передачи." },
                { "Скачайте на второй ПК", "Выберите тот же аккаунт и папку. Включите только скачивание, затем восстановите версию в истории." },
                { "Двусторонний режим", "Оба ПК должны находить сохранение. Более новая версия из облака может заменить локальный прогресс." },
            } },
            { "WebDAV", "Подключите сервер WebDAV", {
                { "Готовый аккаунт", "Включите WebDAV, укажите адрес, логин и пароль. Для Nutstore создайте пароль приложения в настройках безопасности." },
                { "Свой сервер", "Запустите отдельный пакет на своём сервере Linux. Вставьте ссылку для сопряжения в клиент." },
                { "Проверка подключения", "Проверьте и сохраните данные. На другом сервере введите их заново. Для нескольких облаков сначала включите режим мультикопирования." },
            } },
        }
    },
};
