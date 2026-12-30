cmake_minimum_required(VERSION 3.22)
project(GameSaver VERSION 1.5.2 LANGUAGES C RC)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 15)
    set(CMAKE_C23_STANDARD_COMPILE_OPTION "-std=c23")
endif()
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-m64>")
add_link_options(-m64)
set_source_files_properties(src/ui/savevault.rc src/agent/agent.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/savevault.ico")

add_compile_definitions(
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE
    _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A00000B
    SV_APP_VERSION="${PROJECT_VERSION}"
    SV_APP_VERSION_TAG="v${PROJECT_VERSION}"
)

add_library(sv_core STATIC
    third_party/cJSON.c
    third_party/miniz.c
    src/core/sv_util.c
    src/core/sv_log.c
    src/core/sv_i18n.c
    src/core/sv_names.c
    src/core/sv_config.c
    src/core/sv_launcher.c
    src/core/sv_gamedb.c
    src/core/sv_poster.c
    src/core/sv_backup.c
    src/core/sv_http.c
    src/core/sv_cloud.c
    src/core/sv_agent_ipc.c
)
target_include_directories(sv_core PUBLIC src/core third_party)
target_include_directories(sv_core PRIVATE data shared)
target_compile_options(sv_core PRIVATE -O2 -Wall -Wextra -Wno-unused-function)
target_link_libraries(sv_core PUBLIC
    kernel32 user32 shell32 advapi32 ole32 uuid comdlg32
    winhttp crypt32 bcrypt ws2_32
)

# Keep C include paths out of windres, which can split paths containing spaces.
add_library(gamesaver_ui_resources OBJECT src/ui/savevault.rc)
add_library(gamesaver_agent_resources OBJECT src/agent/agent.rc)

# 1. Main WinUI 3 Mica GUI
add_executable(GameSaver WIN32
    src/ui/ui_render.c
    src/ui/ui_dialogs.c
    src/ui/ui_app.c
    src/ui/main.c
    $<TARGET_OBJECTS:gamesaver_ui_resources>
)
target_include_directories(GameSaver PRIVATE src/ui src/core third_party)
target_compile_options(GameSaver PRIVATE "$<$<COMPILE_LANGUAGE:C>:-O2>" "$<$<COMPILE_LANGUAGE:C>:-Wall>" "$<$<COMPILE_LANGUAGE:C>:-Wextra>" "$<$<COMPILE_LANGUAGE:C>:-municode>")
target_link_options(GameSaver PRIVATE -s -municode -mwindows)
set_property(SOURCE src/ui/savevault.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/savevault.manifest")
# Some MinGW GCC builds add a second resource #1 even when the RC embeds a manifest.
# Keep the toolchain's other end files, and leave gs and the test runner untouched.
if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
    string(REGEX MATCH "\\*endfile:[\r\n]+[^\r\n]+" gcc_endfile "${gcc_specs}")
    string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" gui_endfile "${gcc_endfile}")
    if(NOT gui_endfile STREQUAL gcc_endfile)
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gui.specs" CONTENT "@gui_endfile@\n\n" @ONLY)
        target_link_options(GameSaver PRIVATE "-specs=${CMAKE_CURRENT_BINARY_DIR}/gui.specs")
    endif()
endif()
target_link_libraries(GameSaver PRIVATE
    sv_core d3d11 dxgi d2d1 dwrite dcomp dwmapi windowscodecs comctl32 uxtheme imm32
)
if(EXISTS "${CMAKE_SOURCE_DIR}/data/games_db.svdb")
    set_property(TARGET GameSaver APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/data/games_db.svdb")
    add_custom_command(TARGET GameSaver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:GameSaver>/data"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/data/games_db.svdb"
            "$<TARGET_FILE_DIR:GameSaver>/data/games_db.svdb"
    )
endif()

# 2. Ultra-lightweight Background Auto-Backup Daemon (NO D3D/D2D/UI deps)
add_executable(gamesaver_agent WIN32
    src/agent/agent_main.c
    $<TARGET_OBJECTS:gamesaver_agent_resources>
)
set_target_properties(gamesaver_agent PROPERTIES OUTPUT_NAME "gs")
target_include_directories(gamesaver_agent PRIVATE src/core third_party)
target_compile_options(gamesaver_agent PRIVATE "$<$<COMPILE_LANGUAGE:C>:-Os>" "$<$<COMPILE_LANGUAGE:C>:-Wall>" "$<$<COMPILE_LANGUAGE:C>:-Wextra>" "$<$<COMPILE_LANGUAGE:C>:-municode>")
target_link_options(gamesaver_agent PRIVATE -municode -mwindows -s)
target_link_libraries(gamesaver_agent PRIVATE
    sv_core psapi
)

# 3. Comprehensive Test Suite
add_executable(gamesaver_tests
    tests/test_main.c
)
target_include_directories(gamesaver_tests PRIVATE src/core third_party)
target_compile_options(gamesaver_tests PRIVATE -O2 -Wall -Wextra)
target_link_libraries(gamesaver_tests PRIVATE sv_core psapi)
