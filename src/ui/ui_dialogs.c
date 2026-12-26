// clang-format off
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
// clang-format on

#include "sv_types.h"

#include <stdio.h>
#include <stdlib.h>

bool ui_pick_folder_dialog ( HWND owner, const wchar_t* title, char* out_path, size_t cap )
{
    IFileOpenDialog* pfd = nullptr;
    HRESULT          hr =
        CoCreateInstance ( &CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void**) &pfd );
    if ( FAILED ( hr ) || !pfd )
        return false;
    DWORD opts = 0;
    pfd->lpVtbl->GetOptions ( pfd, &opts );
    pfd->lpVtbl->SetOptions ( pfd, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM );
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
    wchar_t wfile[ SV_MAX_PATH ] = { 0 };
    if ( init_name && init_name[ 0 ] )
        sv_utf8_to_wide_buf ( init_name, wfile, SV_MAX_PATH );
    OPENFILENAMEW ofn = {
        .lStructSize = sizeof ( ofn ),
        .hwndOwner   = owner,
        .lpstrFilter = filter,
        .lpstrFile   = wfile,
        .nMaxFile    = SV_MAX_PATH,
        .lpstrDefExt = def_ext,
        .Flags       = OFN_EXPLORER | OFN_NOCHANGEDIR | ( save_mode ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST ),
    };
    BOOL ok = save_mode ? GetSaveFileNameW ( &ofn ) : GetOpenFileNameW ( &ofn );
    if ( ok )
    {
        sv_wide_to_utf8_buf ( wfile, out_path, cap );
        return true;
    }
    return false;
}
