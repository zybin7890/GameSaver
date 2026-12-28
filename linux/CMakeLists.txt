cmake_minimum_required(VERSION 3.22)
project(GameSaver VERSION 1.3.1 LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
    set(CMAKE_C23_STANDARD_COMPILE_OPTION "-std=c23")
endif()

add_compile_options(-std=c23 -m64)
add_link_options(-m64)

add_compile_definitions(
    _DEFAULT_SOURCE
    SV_APP_VERSION="${PROJECT_VERSION}"
    SV_APP_VERSION_TAG="v${PROJECT_VERSION}"
    SV_DATADIR="/usr/share/gamesaver"
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cJSON.c")
    set(SV_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")
else()
    set(SV_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/games_db.svdb")
    set(SV_DATA_DB "${CMAKE_CURRENT_SOURCE_DIR}/../data/games_db.svdb")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/data/games_db.svdb")
    set(SV_DATA_DB "${CMAKE_CURRENT_SOURCE_DIR}/data/games_db.svdb")
else()
    set(SV_DATA_DB "")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../assets/savevault.ico")
    set(SV_ICON_ICO "${CMAKE_CURRENT_SOURCE_DIR}/../assets/savevault.ico")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/savevault.ico")
    set(SV_ICON_ICO "${CMAKE_CURRENT_SOURCE_DIR}/assets/savevault.ico")
else()
    set(SV_ICON_ICO "")
endif()

find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(EXPAT REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)

add_library(sv_third_party STATIC
    "${SV_THIRD_PARTY_DIR}/cJSON.c"
    "${SV_THIRD_PARTY_DIR}/miniz.c"
)
target_include_directories(sv_third_party PUBLIC "${SV_THIRD_PARTY_DIR}")
target_compile_options(sv_third_party PRIVATE -O2 -w)

add_library(sv_core STATIC
    src/core/sv_util.c
    src/core/sv_log.c
    src/core/sv_i18n.c
    src/core/sv_names.c
    src/core/sv_config.c
    src/core/sv_launcher.c
    src/core/sv_poster.c
    src/core/sv_gamedb.c
    src/core/sv_backup.c
    src/core/sv_cloud.c
    src/core/sv_agent_ipc.c
)
target_include_directories(sv_core PUBLIC src/core "${SV_THIRD_PARTY_DIR}")
target_include_directories(sv_core PRIVATE ../data data ../shared shared)
target_compile_options(sv_core PRIVATE -O2 -Wall -Wextra -Wno-unused-function)
target_link_libraries(sv_core PUBLIC
    sv_third_party
    OpenSSL::Crypto
    ZLIB::ZLIB
    EXPAT::EXPAT
    ${CMAKE_DL_LIBS}
    Threads::Threads
)

add_executable(gamesaver
    src/ui/main.c
    src/ui/cli.c
    src/ui/ui_app.c
)
target_include_directories(gamesaver PRIVATE src/ui src/core "${SV_THIRD_PARTY_DIR}")
target_compile_options(gamesaver PRIVATE -O2 -Wall -Wextra)
target_link_libraries(gamesaver PRIVATE
    sv_core
    PkgConfig::GTK3
    m
)

add_executable(gamesaver-agent
    src/agent/agent_main.c
)
set_target_properties(gamesaver-agent PROPERTIES OUTPUT_NAME "gs")
add_custom_command(TARGET gamesaver-agent POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink gs "$<TARGET_FILE_DIR:gamesaver-agent>/gamesaver-agent"
)
add_dependencies(gamesaver gamesaver-agent)
target_include_directories(gamesaver-agent PRIVATE src/core "${SV_THIRD_PARTY_DIR}")
target_compile_options(gamesaver-agent PRIVATE -O2 -Wall -Wextra)
target_link_libraries(gamesaver-agent PRIVATE
    sv_core
)

if(SV_DATA_DB)
    add_custom_command(TARGET gamesaver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gamesaver>/data"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SV_DATA_DB}"
            "$<TARGET_FILE_DIR:gamesaver>/data/games_db.svdb"
    )
endif()

enable_testing()
add_executable(gamesaver_tests
    tests/test_main.c
)
target_include_directories(gamesaver_tests PRIVATE src/core "${SV_THIRD_PARTY_DIR}")
target_compile_options(gamesaver_tests PRIVATE -O2 -Wall -Wextra)
target_link_libraries(gamesaver_tests PRIVATE sv_core)
add_test(NAME gamesaver_tests COMMAND gamesaver_tests)

add_test(NAME gamesaver_headless COMMAND gamesaver --self-test)
set_tests_properties(gamesaver_headless PROPERTIES
    ENVIRONMENT "HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home;GAMESAVER_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home;GAMESAVER_APPDATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-home/data;GAMESAVER_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-home/cache;GAMESAVER_LOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-home/logs;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/config;XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/cache;WINEPREFIX=;GAMESAVER_STEAM_ROOT=;DISPLAY=;WAYLAND_DISPLAY=;GDK_BACKEND=x11;G_DEBUG=fatal-criticals"
    PASS_REGULAR_EXPRESSION "PASS .*gui=headless-core")
