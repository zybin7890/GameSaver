// clang-format off
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
// clang-format on

#include "sv_types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

bool ui_reveal_file ( const wchar_t* file )
{
    PIDLIST_ABSOLUTE item = ILCreateFromPathW ( file );
    if ( !item )
        return false;
    HRESULT hr = SHOpenFolderAndSelectItems ( item, 0, nullptr, 0 );
    ILFree ( item );
    return SUCCEEDED ( hr );
}

static size_t parse_win32_filter_specs ( const wchar_t* filter, COMDLG_FILTERSPEC* out_specs, size_t max_specs )
{
    if ( !filter || !filter[ 0 ] || !out_specs || max_specs == 0 )
        return 0;

    size_t         count = 0;
    const wchar_t* p     = filter;
    while ( *p && count < max_specs )
    {
        const wchar_t* name     = p;
        size_t         name_len = wcslen ( name );
        p += name_len + 1;
        if ( !*p )
            break;
        const wchar_t* spec     = p;
        size_t         spec_len = wcslen ( spec );
        p += spec_len + 1;

        out_specs[ count ].pszName = name;
        out_specs[ count ].pszSpec = spec;
        ++count;
    }
    return count;
}

bool ui_pick_folder_dialog ( HWND owner, const wchar_t* title, char* out_path, size_t cap )
{
    IFileOpenDialog* pfd = nullptr;
    HRESULT          hr =
        CoCreateInstance ( &CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void**) &pfd );
    if ( FAILED ( hr ) || !pfd )
        return false;
    DWORD opts = 0;
    pfd->lpVtbl->GetOptions ( pfd, &opts );
    pfd->lpVtbl->SetOptions ( pfd, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST );
    if ( title && title[ 0 ] )
        pfd->lpVtbl->SetTitle ( pfd, title );
    bool ok = false;
    if ( SUCCEEDED ( pfd->lpVtbl->Show ( pfd, owner ) ) )
    {
        IShellItem* psi = nullptr;
        if ( SUCCEEDED ( pfd->lpVtbl->GetResult ( pfd, &psi ) ) && psi )
        {
            PWSTR wpath = nullptr;
            if ( SUCCEEDED ( psi->lpVtbl->GetDisplayName ( psi, SIGDN_FILESYSPATH, &wpath ) ) && wpath )
            {
                sv_wide_to_utf8_buf ( wpath, out_path, cap );
                CoTaskMemFree ( wpath );
                ok = true;
            }
            psi->lpVtbl->Release ( psi );
        }
    }
    pfd->lpVtbl->Release ( pfd );
    return ok;
}

bool ui_pick_file_dialog (
    HWND           owner,
    bool           save_mode,
    const wchar_t* filter,
    const wchar_t* def_ext,
    const char*    init_name,
    char*          out_path,
    size_t         cap
)
{
    if ( !out_path || cap == 0 )
        return false;
    out_path[ 0 ] = '\0';

    IFileDialog* pfd = nullptr;
    HRESULT      hr  = save_mode ? CoCreateInstance (
                                       &CLSID_FileSaveDialog,
                                       nullptr,
                                       CLSCTX_INPROC_SERVER,
                                       &IID_IFileSaveDialog,
                                       (void**) &pfd
                                   )
                                 : CoCreateInstance (
                                       &CLSID_FileOpenDialog,
                                       nullptr,
                                       CLSCTX_INPROC_SERVER,
                                       &IID_IFileOpenDialog,
                                       (void**) &pfd
                                   );
    if ( FAILED ( hr ) || !pfd )
        return false;

    DWORD opts = 0;
    pfd->lpVtbl->GetOptions ( pfd, &opts );
    opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    if ( save_mode )
        opts |= FOS_OVERWRITEPROMPT;
    else
        opts |= FOS_FILEMUSTEXIST;
    pfd->lpVtbl->SetOptions ( pfd, opts );

    COMDLG_FILTERSPEC specs[ 16 ];
    size_t            spec_cnt = parse_win32_filter_specs ( filter, specs, 16 );
    if ( spec_cnt > 0 )
    {
        pfd->lpVtbl->SetFileTypes ( pfd, (UINT) spec_cnt, specs );
        pfd->lpVtbl->SetFileTypeIndex ( pfd, 1 );
    }

    if ( def_ext && def_ext[ 0 ] )
    {
        const wchar_t* ext = ( def_ext[ 0 ] == L'.' ) ? ( def_ext + 1 ) : def_ext;
        if ( ext[ 0 ] )
            pfd->lpVtbl->SetDefaultExtension ( pfd, ext );
    }

    if ( init_name && init_name[ 0 ] )
    {
        char full_or_name[ SV_MAX_PATH ];
        sv_strlcpy ( full_or_name, init_name, sizeof ( full_or_name ) );
        const char* base_u8 = sv_path_basename ( full_or_name );
        if ( base_u8 && base_u8[ 0 ] )
        {
            wchar_t wname[ SV_MAX_PATH ] = { 0 };
            sv_utf8_to_wide_buf ( base_u8, wname, SV_MAX_PATH );
            pfd->lpVtbl->SetFileName ( pfd, wname );
        }
        if ( base_u8 != full_or_name )
        {
            char dir_u8[ SV_MAX_PATH ] = "";
            sv_path_dirname ( dir_u8, sizeof ( dir_u8 ), full_or_name );
            if ( dir_u8[ 0 ] && sv_dir_exists ( dir_u8 ) )
            {
                wchar_t wdir[ SV_MAX_PATH ] = { 0 };
                sv_utf8_to_wide_buf ( dir_u8, wdir, SV_MAX_PATH );
                IShellItem* psi_folder = nullptr;
                if ( SUCCEEDED ( SHCreateItemFromParsingName ( wdir, nullptr, &IID_IShellItem, (void**) &psi_folder ) )
                     && psi_folder )
                {
                    pfd->lpVtbl->SetFolder ( pfd, psi_folder );
                    psi_folder->lpVtbl->Release ( psi_folder );
                }
            }
        }
    }

    bool ok = false;
    if ( SUCCEEDED ( pfd->lpVtbl->Show ( pfd, owner ) ) )
    {
        IShellItem* psi = nullptr;
        if ( SUCCEEDED ( pfd->lpVtbl->GetResult ( pfd, &psi ) ) && psi )
        {
            PWSTR wpath = nullptr;
            if ( SUCCEEDED ( psi->lpVtbl->GetDisplayName ( psi, SIGDN_FILESYSPATH, &wpath ) ) && wpath )
            {
                sv_wide_to_utf8_buf ( wpath, out_path, cap );
                CoTaskMemFree ( wpath );
                ok = ( out_path[ 0 ] != '\0' );
            }
            psi->lpVtbl->Release ( psi );
        }
    }

    pfd->lpVtbl->Release ( pfd );
    return ok;
}
