// clang-format off
#define COBJMACROS
#include "ui_render.h"
#include "sv_types.h"

#include <dwmapi.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <commoncontrols.h>
#include <commctrl.h>
// clang-format on

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const IID IID_IImageList_sv = { 0x46EB5926, 0x582E, 0x4017, { 0x9F, 0xDF, 0xE8, 0x99, 0x8D, 0xAA, 0x09, 0x50 } };

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

typedef struct IDCompositionVisualVtbl
{
    HRESULT ( STDMETHODCALLTYPE* QueryInterface ) ( IDCompositionVisual*, REFIID, void** );
    ULONG ( STDMETHODCALLTYPE* AddRef ) ( IDCompositionVisual* );
    ULONG ( STDMETHODCALLTYPE* Release ) ( IDCompositionVisual* );
    HRESULT ( STDMETHODCALLTYPE* SetOffsetX_Anim ) ( IDCompositionVisual*, void* );
    HRESULT ( STDMETHODCALLTYPE* SetOffsetX ) ( IDCompositionVisual*, float );
    HRESULT ( STDMETHODCALLTYPE* SetOffsetY_Anim ) ( IDCompositionVisual*, void* );
    HRESULT ( STDMETHODCALLTYPE* SetOffsetY ) ( IDCompositionVisual*, float );
    HRESULT ( STDMETHODCALLTYPE* SetTransform_Obj ) ( IDCompositionVisual*, void* );
    HRESULT ( STDMETHODCALLTYPE* SetTransform_Mat ) ( IDCompositionVisual*, const void* );
    HRESULT ( STDMETHODCALLTYPE* SetTransformParent ) ( IDCompositionVisual*, IDCompositionVisual* );
    HRESULT ( STDMETHODCALLTYPE* SetEffect ) ( IDCompositionVisual*, void* );
    HRESULT ( STDMETHODCALLTYPE* SetBitmapInterpolationMode ) ( IDCompositionVisual*, int );
    HRESULT ( STDMETHODCALLTYPE* SetBorderMode ) ( IDCompositionVisual*, int );
    HRESULT ( STDMETHODCALLTYPE* SetClip_Obj ) ( IDCompositionVisual*, void* );
    HRESULT ( STDMETHODCALLTYPE* SetClip_Rect ) ( IDCompositionVisual*, const D2D_RECT_F* );
    HRESULT ( STDMETHODCALLTYPE* SetContent ) ( IDCompositionVisual*, IUnknown* );
} IDCompositionVisualVtbl;
struct IDCompositionVisual
{
    const IDCompositionVisualVtbl* lpVtbl;
};

typedef struct IDCompositionTargetVtbl
{
    HRESULT ( STDMETHODCALLTYPE* QueryInterface ) ( IDCompositionTarget*, REFIID, void** );
    ULONG ( STDMETHODCALLTYPE* AddRef ) ( IDCompositionTarget* );
    ULONG ( STDMETHODCALLTYPE* Release ) ( IDCompositionTarget* );
    HRESULT ( STDMETHODCALLTYPE* SetRoot ) ( IDCompositionTarget*, IDCompositionVisual* );
} IDCompositionTargetVtbl;
struct IDCompositionTarget
{
    const IDCompositionTargetVtbl* lpVtbl;
};

typedef struct IDCompositionDeviceVtbl
{
    HRESULT ( STDMETHODCALLTYPE* QueryInterface ) ( IDCompositionDevice*, REFIID, void** );
    ULONG ( STDMETHODCALLTYPE* AddRef ) ( IDCompositionDevice* );
    ULONG ( STDMETHODCALLTYPE* Release ) ( IDCompositionDevice* );
    HRESULT ( STDMETHODCALLTYPE* Commit ) ( IDCompositionDevice* );
    HRESULT ( STDMETHODCALLTYPE* WaitForCommitCompletion ) ( IDCompositionDevice* );
    HRESULT ( STDMETHODCALLTYPE* GetFrameStatistics ) ( IDCompositionDevice*, void* );
    HRESULT ( STDMETHODCALLTYPE* CreateTargetForHwnd ) ( IDCompositionDevice*, HWND, BOOL, IDCompositionTarget** );
    HRESULT ( STDMETHODCALLTYPE* CreateVisual ) ( IDCompositionDevice*, IDCompositionVisual** );
} IDCompositionDeviceVtbl;
struct IDCompositionDevice
{
    const IDCompositionDeviceVtbl* lpVtbl;
};

extern HRESULT WINAPI DCompositionCreateDevice ( IDXGIDevice* dxgiDevice, REFIID iid, void** dcompositionDevice );

static const IID IID_IDCompositionDevice_sv =
    { 0xC37EA93A, 0xE7AA, 0x450D, { 0xB1, 0x6F, 0x97, 0x46, 0xCB, 0x04, 0x07, 0xF3 } };
static const IID IID_ID2D1Factory1_sv =
    { 0xbb12d362, 0xdaee, 0x4b9a, { 0xaa, 0x1d, 0x14, 0xba, 0x40, 0x1c, 0xfa, 0x1f } };
static const IID IID_IDWriteFactory_sv =
    { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };
static const IID IID_IDXGIFactory2_sv =
    { 0x50c83a1c, 0xe072, 0x4c48, { 0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0 } };

#define SAFE_RELEASE( p )                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        if ( p )                                                                                                       \
        {                                                                                                              \
            ( (IUnknown*) ( p ) )->lpVtbl->Release ( (IUnknown*) ( p ) );                                              \
            ( p ) = nullptr;                                                                                           \
        }                                                                                                              \
    }                                                                                                                  \
    while ( 0 )

static void release_swap_target ( UiRenderer* r )
{
    if ( r->d2d_ctx )
        ID2D1DeviceContext_SetTarget ( r->d2d_ctx, nullptr );
    SAFE_RELEASE ( r->target_bmp );
}

static bool create_swap_target ( UiRenderer* r )
{
    if ( !r->swap_chain || !r->d2d_ctx )
        return false;
    IDXGISurface* surf = nullptr;
    HRESULT       hr   = IDXGISwapChain1_GetBuffer ( r->swap_chain, 0, &IID_IDXGISurface, (void**) &surf );
    if ( FAILED ( hr ) || !surf )
        return false;

    D2D1_BITMAP_PROPERTIES1 bp = {
        .pixelFormat   = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
        .dpiX          = 96.0f * r->dpi_scale,
        .dpiY          = 96.0f * r->dpi_scale,
        .bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
    };
    hr = ID2D1DeviceContext_CreateBitmapFromDxgiSurface ( r->d2d_ctx, surf, &bp, &r->target_bmp );
    SAFE_RELEASE ( surf );
    if ( FAILED ( hr ) || !r->target_bmp )
        return false;

    ID2D1DeviceContext_SetTarget ( r->d2d_ctx, (struct ID2D1Image*) r->target_bmp );
    ID2D1RenderTarget_SetDpi ( (ID2D1RenderTarget*) r->d2d_ctx, 96.0f * r->dpi_scale, 96.0f * r->dpi_scale );
    return true;
}

static IDWriteTextFormat* make_tf_loc (
    IDWriteFactory*    dw,
    const wchar_t*     family,
    float              size,
    DWRITE_FONT_WEIGHT weight,
    const wchar_t*     locale
)
{
    IDWriteTextFormat* tf  = nullptr;
    const wchar_t*     loc = ( locale && locale[ 0 ] ) ? locale : L"zh-CN";
    HRESULT            hr  = IDWriteFactory_CreateTextFormat (
        dw,
        family,
        nullptr,
        weight,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        size,
        loc,
        &tf
    );
    if ( FAILED ( hr ) && wcscmp ( family, L"Segoe Fluent Icons" ) == 0 )
    {
        IDWriteFactory_CreateTextFormat (
            dw,
            L"Segoe MDL2 Assets",
            nullptr,
            weight,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            size,
            L"en-US",
            &tf
        );
    }
    if ( tf )
    {
        DWRITE_TRIMMING      trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        IDWriteInlineObject* ell  = nullptr;
        IDWriteFactory_CreateEllipsisTrimmingSign ( dw, tf, &ell );
        IDWriteTextFormat_SetTrimming ( tf, &trim, ell );
        if ( ell )
            IDWriteInlineObject_Release ( ell );
    }
    return tf;
}

static IDWriteTextFormat* make_tf ( IDWriteFactory* dw, const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight )
{
    return make_tf_loc ( dw, family, size, weight, L"zh-CN" );
}

void ui_renderer_set_locale ( UiRenderer* r, const wchar_t* locale, const wchar_t* font_family )
{
    if ( !r || !r->dw_factory )
        return;
    const wchar_t*     fam     = ( font_family && font_family[ 0 ] ) ? font_family : L"Microsoft YaHei UI";
    const wchar_t*     loc     = ( locale && locale[ 0 ] ) ? locale : L"zh-CN";
    IDWriteTextFormat* t_page  = make_tf_loc ( r->dw_factory, fam, 22.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    IDWriteTextFormat* t_title = make_tf_loc ( r->dw_factory, fam, 18.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    IDWriteTextFormat* t_hero  = make_tf_loc ( r->dw_factory, fam, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    IDWriteTextFormat* t_head  = make_tf_loc ( r->dw_factory, fam, 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    IDWriteTextFormat* t_body  = make_tf_loc ( r->dw_factory, fam, 13.0f, DWRITE_FONT_WEIGHT_NORMAL, loc );
    IDWriteTextFormat* t_bodyb = make_tf_loc ( r->dw_factory, fam, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    IDWriteTextFormat* t_cap   = make_tf_loc ( r->dw_factory, fam, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, loc );
    IDWriteTextFormat* t_capb  = make_tf_loc ( r->dw_factory, fam, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, loc );
    if ( t_page )
    {
        SAFE_RELEASE ( r->tf_page_title );
        r->tf_page_title = t_page;
    }
    if ( t_title )
    {
        SAFE_RELEASE ( r->tf_title );
        r->tf_title = t_title;
    }
    if ( t_hero )
    {
        SAFE_RELEASE ( r->tf_hero_title );
        r->tf_hero_title = t_hero;
    }
    if ( t_head )
    {
        SAFE_RELEASE ( r->tf_heading );
        r->tf_heading = t_head;
    }
    if ( t_body )
    {
        SAFE_RELEASE ( r->tf_body );
        r->tf_body = t_body;
    }
    if ( t_bodyb )
    {
        SAFE_RELEASE ( r->tf_body_bold );
        r->tf_body_bold = t_bodyb;
    }
    if ( t_cap )
    {
        SAFE_RELEASE ( r->tf_caption );
        r->tf_caption = t_cap;
    }
    if ( t_capb )
    {
        SAFE_RELEASE ( r->tf_caption_bold );
        r->tf_caption_bold = t_capb;
    }
}

float ui_measure_text_width ( UiRenderer* r, IDWriteTextFormat* tf, const char* utf8 )
{
    if ( !r || !r->dw_factory || !tf || !utf8 || !utf8[ 0 ] )
        return 0.0f;
    wchar_t* wtxt = sv_utf8_to_wide ( utf8 );
    if ( !wtxt )
        return 0.0f;
    IDWriteTextLayout* layout = nullptr;
    float              w      = 0.0f;
    HRESULT            hr =
        IDWriteFactory_CreateTextLayout ( r->dw_factory, wtxt, (UINT32) wcslen ( wtxt ), tf, 4096.0f, 128.0f, &layout );
    if ( SUCCEEDED ( hr ) && layout )
    {
        DWRITE_TEXT_METRICS m = { 0 };
        if ( SUCCEEDED ( IDWriteTextLayout_GetMetrics ( layout, &m ) ) )
        {
            w = m.widthIncludingTrailingWhitespace;
        }
        IDWriteTextLayout_Release ( layout );
    }
    free ( wtxt );
    return w;
}

void ui_renderer_apply_mica ( HWND hwnd, bool dark_mode )
{
    WTA_OPTIONS caption = { .dwFlags = WTNCA_VALIDBITS, .dwMask = WTNCA_VALIDBITS };
    SetWindowThemeAttribute ( hwnd, WTA_NONCLIENT, &caption, sizeof ( caption ) );
    BOOL dark = dark_mode ? TRUE : FALSE;
    DwmSetWindowAttribute ( hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof ( dark ) );

    BOOL disable_trans = FALSE;
    DwmSetWindowAttribute ( hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disable_trans, sizeof ( disable_trans ) );

    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute ( hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof ( corner ) );

    int backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
    DwmSetWindowAttribute ( hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof ( backdrop ) );

    MARGINS m = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea ( hwnd, &m );
}

bool ui_renderer_init ( UiRenderer* r, HWND hwnd, float dpi_scale )
{
    memset ( r, 0, sizeof ( *r ) );
    r->hwnd      = hwnd;
    r->dpi_scale = dpi_scale > 0.5f ? dpi_scale : 1.0f;

    RECT rc;
    GetClientRect ( hwnd, &rc );
    r->px_w = (UINT) ( ( rc.right - rc.left ) > 1 ? ( rc.right - rc.left ) : 1200 );
    r->px_h = (UINT) ( ( rc.bottom - rc.top ) > 1 ? ( rc.bottom - rc.top ) : 780 );

    D3D_FEATURE_LEVEL fl;
    HRESULT           hr = D3D11CreateDevice (
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        &r->d3d_device,
        &fl,
        nullptr
    );
    if ( FAILED ( hr ) )
    {
        hr = D3D11CreateDevice (
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            &r->d3d_device,
            &fl,
            nullptr
        );
    }
    if ( FAILED ( hr ) || !r->d3d_device )
        return false;

    hr = ID3D11Device_QueryInterface ( r->d3d_device, &IID_IDXGIDevice, (void**) &r->dxgi_device );
    if ( FAILED ( hr ) || !r->dxgi_device )
        return false;

    IDXGIAdapter* adapter = nullptr;
    IDXGIDevice_GetAdapter ( r->dxgi_device, &adapter );
    IDXGIFactory2* dxgi_factory = nullptr;
    if ( adapter )
    {
        IDXGIAdapter_GetParent ( adapter, &IID_IDXGIFactory2_sv, (void**) &dxgi_factory );
        IDXGIAdapter_Release ( adapter );
    }
    if ( !dxgi_factory )
        return false;

    DXGI_SWAP_CHAIN_DESC1 scd = {
        .Width       = r->px_w,
        .Height      = r->px_h,
        .Format      = DXGI_FORMAT_B8G8R8A8_UNORM,
        .SampleDesc  = { 1, 0 },
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
        .BufferCount = 2,
        .Scaling     = DXGI_SCALING_STRETCH,
        .SwapEffect  = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,
        .AlphaMode   = DXGI_ALPHA_MODE_PREMULTIPLIED,
    };
    hr = IDXGIFactory2_CreateSwapChainForComposition (
        dxgi_factory,
        (IUnknown*) r->dxgi_device,
        &scd,
        nullptr,
        &r->swap_chain
    );
    IDXGIFactory2_Release ( dxgi_factory );
    if ( FAILED ( hr ) || !r->swap_chain )
        return false;

    hr = D2D1CreateFactory (
        D2D1_FACTORY_TYPE_SINGLE_THREADED,
        &IID_ID2D1Factory1_sv,
        nullptr,
        (void**) &r->d2d_factory
    );
    if ( FAILED ( hr ) || !r->d2d_factory )
        return false;

    hr = ID2D1Factory1_CreateDevice ( r->d2d_factory, r->dxgi_device, &r->d2d_device );
    if ( FAILED ( hr ) || !r->d2d_device )
        return false;

    hr = ID2D1Device_CreateDeviceContext ( r->d2d_device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &r->d2d_ctx );
    if ( FAILED ( hr ) || !r->d2d_ctx )
        return false;

    D2D1_COLOR_F white = { 1.0f, 1.0f, 1.0f, 1.0f };
    ID2D1RenderTarget_CreateSolidColorBrush ( (ID2D1RenderTarget*) r->d2d_ctx, &white, nullptr, &r->brush );
    ID2D1RenderTarget_SetTextAntialiasMode ( (ID2D1RenderTarget*) r->d2d_ctx, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE );

    hr = DWriteCreateFactory ( DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory_sv, (IUnknown**) &r->dw_factory );
    if ( FAILED ( hr ) || !r->dw_factory )
        return false;

    r->tf_page_title   = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 26.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_title        = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 22.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_hero_title   = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 17.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_heading      = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 15.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_body         = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 13.0f, DWRITE_FONT_WEIGHT_NORMAL );
    r->tf_body_bold    = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_caption      = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 11.5f, DWRITE_FONT_WEIGHT_NORMAL );
    r->tf_caption_bold = make_tf ( r->dw_factory, L"Microsoft YaHei UI", 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD );
    r->tf_icon         = make_tf ( r->dw_factory, L"Segoe Fluent Icons", 15.0f, DWRITE_FONT_WEIGHT_NORMAL );
    r->tf_icon_lg      = make_tf ( r->dw_factory, L"Segoe Fluent Icons", 19.0f, DWRITE_FONT_WEIGHT_NORMAL );

    CoCreateInstance (
        &CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        &IID_IWICImagingFactory,
        (void**) &r->wic_factory
    );

    hr = DCompositionCreateDevice ( r->dxgi_device, &IID_IDCompositionDevice_sv, (void**) &r->dcomp_dev );
    if ( FAILED ( hr ) || !r->dcomp_dev )
        return false;

    hr = r->dcomp_dev->lpVtbl->CreateTargetForHwnd ( r->dcomp_dev, hwnd, TRUE, &r->dcomp_target );
    if ( FAILED ( hr ) || !r->dcomp_target )
        return false;

    hr = r->dcomp_dev->lpVtbl->CreateVisual ( r->dcomp_dev, &r->dcomp_visual );
    if ( FAILED ( hr ) || !r->dcomp_visual )
        return false;

    r->dcomp_visual->lpVtbl->SetContent ( r->dcomp_visual, (IUnknown*) r->swap_chain );
    r->dcomp_target->lpVtbl->SetRoot ( r->dcomp_target, r->dcomp_visual );
    r->dcomp_dev->lpVtbl->Commit ( r->dcomp_dev );

    return create_swap_target ( r );
}

void ui_renderer_free ( UiRenderer* r )
{
    release_swap_target ( r );
    SAFE_RELEASE ( r->dcomp_visual );
    SAFE_RELEASE ( r->dcomp_target );
    SAFE_RELEASE ( r->dcomp_dev );
    SAFE_RELEASE ( r->wic_factory );

    SAFE_RELEASE ( r->tf_page_title );
    SAFE_RELEASE ( r->tf_title );
    SAFE_RELEASE ( r->tf_hero_title );
    SAFE_RELEASE ( r->tf_heading );
    SAFE_RELEASE ( r->tf_body );
    SAFE_RELEASE ( r->tf_body_bold );
    SAFE_RELEASE ( r->tf_caption );
    SAFE_RELEASE ( r->tf_caption_bold );
    SAFE_RELEASE ( r->tf_icon );
    SAFE_RELEASE ( r->tf_icon_lg );
    SAFE_RELEASE ( r->dw_factory );

    SAFE_RELEASE ( r->brush );
    SAFE_RELEASE ( r->d2d_ctx );
    SAFE_RELEASE ( r->d2d_device );
    SAFE_RELEASE ( r->d2d_factory );

    SAFE_RELEASE ( r->swap_chain );
    SAFE_RELEASE ( r->dxgi_device );
    SAFE_RELEASE ( r->d3d_device );
    memset ( r, 0, sizeof ( *r ) );
}

bool ui_renderer_resize ( UiRenderer* r, UINT px_w, UINT px_h, float dpi_scale )
{
    if ( !r->swap_chain || px_w == 0 || px_h == 0 )
        return false;
    r->px_w      = px_w;
    r->px_h      = px_h;
    r->dpi_scale = dpi_scale > 0.5f ? dpi_scale : 1.0f;
    release_swap_target ( r );
    HRESULT hr = IDXGISwapChain1_ResizeBuffers ( r->swap_chain, 0, px_w, px_h, DXGI_FORMAT_UNKNOWN, 0 );
    if ( FAILED ( hr ) )
        return false;
    return create_swap_target ( r );
}

bool ui_renderer_begin ( UiRenderer* r )
{
    if ( !r->d2d_ctx || !r->target_bmp )
        return false;
    ID2D1RenderTarget* rt = (ID2D1RenderTarget*) r->d2d_ctx;
    ID2D1RenderTarget_BeginDraw ( rt );
    D2D1_COLOR_F clear_col = { 0.0f, 0.0f, 0.0f, 0.0f };
    ID2D1RenderTarget_Clear ( rt, &clear_col );
    return true;
}

void ui_renderer_end ( UiRenderer* r )
{
    ID2D1RenderTarget* rt = (ID2D1RenderTarget*) r->d2d_ctx;
    HRESULT            hr = ID2D1RenderTarget_EndDraw ( rt, nullptr, nullptr );
    if ( SUCCEEDED ( hr ) )
    {
        IDXGISwapChain1_Present ( r->swap_chain, 1, 0 );
        r->dcomp_dev->lpVtbl->Commit ( r->dcomp_dev );
    }
}

static bool convert_wic_source_to_d2d ( UiRenderer* r, IWICBitmapSource* src, UiBitmap* out )
{
    if ( !r || !r->wic_factory || !r->d2d_ctx || !src || !out )
        return false;
    memset ( out, 0, sizeof ( *out ) );

    IWICFormatConverter* conv = nullptr;
    HRESULT              hr   = IWICImagingFactory_CreateFormatConverter ( r->wic_factory, &conv );
    if ( FAILED ( hr ) || !conv )
        return false;

    hr = IWICFormatConverter_Initialize (
        conv,
        src,
        &GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,
        nullptr,
        0.0,
        WICBitmapPaletteTypeCustom
    );
    if ( SUCCEEDED ( hr ) )
    {
        UINT pw = 0, ph = 0;
        IWICBitmapSource_GetSize ( (IWICBitmapSource*) conv, &pw, &ph );
        if ( pw > 0 && ph > 0 )
        {
            ID2D1RenderTarget* rt = (ID2D1RenderTarget*) r->d2d_ctx;
            hr = ID2D1RenderTarget_CreateBitmapFromWicBitmap ( rt, (IWICBitmapSource*) conv, nullptr, &out->bmp );
            if ( SUCCEEDED ( hr ) && out->bmp )
            {
                out->w = (float) pw;
                out->h = (float) ph;
            }
        }
    }
    SAFE_RELEASE ( conv );
    return out->bmp != nullptr;
}

bool ui_load_bitmap_file ( UiRenderer* r, const char* utf8_path, UiBitmap* out )
{
    if ( !r || !r->wic_factory || !utf8_path || !utf8_path[ 0 ] || !out )
        return false;
    memset ( out, 0, sizeof ( *out ) );
    wchar_t* wpath = sv_utf8_to_wide ( utf8_path );
    if ( !wpath )
        return false;

    IWICBitmapDecoder*     dec   = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    bool                   ok    = false;
    if ( SUCCEEDED ( IWICImagingFactory_CreateDecoderFromFilename (
             r->wic_factory,
             wpath,
             nullptr,
             GENERIC_READ,
             WICDecodeMetadataCacheOnLoad,
             &dec
         ) )
         && dec )
    {
        if ( SUCCEEDED ( IWICBitmapDecoder_GetFrame ( dec, 0, &frame ) ) && frame )
        {
            ok = convert_wic_source_to_d2d ( r, (IWICBitmapSource*) frame, out );
        }
    }
    SAFE_RELEASE ( frame );
    SAFE_RELEASE ( dec );
    free ( wpath );
    return ok;
}

bool ui_load_exe_icon_bitmap ( UiRenderer* r, const char* utf8_path, UiBitmap* out )
{
    if ( !r || !r->wic_factory || !utf8_path || !utf8_path[ 0 ] || !out )
        return false;
    memset ( out, 0, sizeof ( *out ) );
    wchar_t* wpath = sv_utf8_to_wide ( utf8_path );
    if ( !wpath )
        return false;

    SHFILEINFOW sfi = { 0 };
    bool        ok  = false;
    if ( SHGetFileInfoW ( wpath, 0, &sfi, sizeof ( sfi ), SHGFI_SYSICONINDEX ) )
    {
        IImageList* iml = nullptr;
        if ( SUCCEEDED ( SHGetImageList ( SHIL_JUMBO, &IID_IImageList_sv, (void**) &iml ) ) && iml )
        {
            HICON hico = nullptr;
            if ( SUCCEEDED ( iml->lpVtbl->GetIcon ( iml, sfi.iIcon, ILD_TRANSPARENT, &hico ) ) && hico )
            {
                IWICBitmap* wbmp = nullptr;
                if ( SUCCEEDED ( IWICImagingFactory_CreateBitmapFromHICON ( r->wic_factory, hico, &wbmp ) ) && wbmp )
                {
                    ok = convert_wic_source_to_d2d ( r, (IWICBitmapSource*) wbmp, out );
                    SAFE_RELEASE ( wbmp );
                }
                DestroyIcon ( hico );
            }
            iml->lpVtbl->Release ( iml );
        }
    }
    if ( !ok )
    {
        memset ( &sfi, 0, sizeof ( sfi ) );
        if ( SHGetFileInfoW ( wpath, 0, &sfi, sizeof ( sfi ), SHGFI_ICON | SHGFI_LARGEICON ) && sfi.hIcon )
        {
            IWICBitmap* wbmp = nullptr;
            if ( SUCCEEDED ( IWICImagingFactory_CreateBitmapFromHICON ( r->wic_factory, sfi.hIcon, &wbmp ) ) && wbmp )
            {
                ok = convert_wic_source_to_d2d ( r, (IWICBitmapSource*) wbmp, out );
                SAFE_RELEASE ( wbmp );
            }
            DestroyIcon ( sfi.hIcon );
        }
    }
    free ( wpath );
    return ok;
}

bool ui_load_app_icon_bitmap ( UiRenderer* r, UiBitmap* out )
{
    if ( !r || !r->wic_factory || !out )
        return false;
    memset ( out, 0, sizeof ( *out ) );
    HICON hico = (HICON)
        LoadImageW ( GetModuleHandleW ( nullptr ), MAKEINTRESOURCEW ( 101 ), IMAGE_ICON, 64, 64, LR_DEFAULTCOLOR );
    if ( !hico )
        return false;
    IWICBitmap* wbmp = nullptr;
    bool        ok   = false;
    if ( SUCCEEDED ( IWICImagingFactory_CreateBitmapFromHICON ( r->wic_factory, hico, &wbmp ) ) && wbmp )
    {
        ok = convert_wic_source_to_d2d ( r, (IWICBitmapSource*) wbmp, out );
        SAFE_RELEASE ( wbmp );
    }
    DestroyIcon ( hico );
    return ok;
}

void ui_bitmap_free ( UiBitmap* ub )
{
    if ( !ub )
        return;
    SAFE_RELEASE ( ub->bmp );
    ub->w = 0.0f;
    ub->h = 0.0f;
}

void ui_draw_bitmap_round (
    UiRenderer*     r,
    const UiBitmap* ub,
    float           x,
    float           y,
    float           w,
    float           h,
    float           rad,
    float           opacity,
    bool            aspect_fill
)
{
    if ( !r || !r->d2d_ctx || !ub || !ub->bmp || ub->w <= 0.0f || ub->h <= 0.0f || w <= 0.0f || h <= 0.0f )
        return;

    ID2D1RenderTarget*           rt  = (ID2D1RenderTarget*) r->d2d_ctx;
    D2D1_BITMAP_BRUSH_PROPERTIES bbp = {
        .extendModeX       = D2D1_EXTEND_MODE_CLAMP,
        .extendModeY       = D2D1_EXTEND_MODE_CLAMP,
        .interpolationMode = D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
    };

    float sx     = w / ub->w;
    float sy     = h / ub->h;
    float scale  = aspect_fill ? ( sx > sy ? sx : sy ) : ( sx < sy ? sx : sy );
    float draw_w = ub->w * scale;
    float draw_h = ub->h * scale;
    float ox     = x + ( w - draw_w ) * 0.5f;
    float oy     = y + ( h - draw_h ) * 0.5f;

    D2D1_BRUSH_PROPERTIES bp = {
        .opacity   = opacity,
        .transform = {
            ._11 = scale,
            ._12 = 0.0f,
            ._21 = 0.0f,
            ._22 = scale,
            ._31 = ox,
            ._32 = oy,
        },
    };

    ID2D1BitmapBrush* bbrush = nullptr;
    HRESULT           hr     = rt->lpVtbl->CreateBitmapBrush ( rt, ub->bmp, &bbp, &bp, &bbrush );
    if ( SUCCEEDED ( hr ) && bbrush )
    {
        D2D1_ROUNDED_RECT rr = { { x, y, x + w, y + h }, rad, rad };
        ID2D1RenderTarget_FillRoundedRectangle ( rt, &rr, (ID2D1Brush*) bbrush );
        SAFE_RELEASE ( bbrush );
    }
}

void ui_draw_bitmap_hq ( UiRenderer* r, const UiBitmap* ub, float x, float y, float w, float h )
{
    if ( !r || !r->d2d_ctx || !ub || !ub->bmp || ub->w <= 0.0f || ub->h <= 0.0f || w <= 0.0f || h <= 0.0f )
        return;
    D2D1_RECT_F dst = { x, y, x + w, y + h };
    D2D1_RECT_F src = { 0.0f, 0.0f, ub->w, ub->h };
    r->d2d_ctx->lpVtbl
        ->DrawBitmap ( r->d2d_ctx, ub->bmp, &dst, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &src, nullptr );
}

void ui_fill_round_rect ( UiRenderer* r, float x, float y, float w, float h, float rad, D2D1_COLOR_F col )
{
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_ROUNDED_RECT rr = { { x, y, x + w, y + h }, rad, rad };
    ID2D1RenderTarget_FillRoundedRectangle ( (ID2D1RenderTarget*) r->d2d_ctx, &rr, (ID2D1Brush*) r->brush );
}

void ui_fill_linear_gradient_round_rect (
    UiRenderer*  r,
    float        x,
    float        y,
    float        w,
    float        h,
    float        rad,
    float        x0,
    float        y0,
    float        x1,
    float        y1,
    D2D1_COLOR_F col0,
    D2D1_COLOR_F col1
)
{
    if ( !r || !r->d2d_ctx )
        return;
    ID2D1RenderTarget* rt         = (ID2D1RenderTarget*) r->d2d_ctx;
    D2D1_GRADIENT_STOP stops[ 2 ] = {
        { 0.0f, col0 },
        { 1.0f, col1 },
    };
    ID2D1GradientStopCollection* gsc = nullptr;
    HRESULT                      hr =
        rt->lpVtbl->CreateGradientStopCollection ( rt, stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &gsc );
    if ( SUCCEEDED ( hr ) && gsc )
    {
        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lgbp = {
            .startPoint = { x0, y0 },
            .endPoint   = { x1, y1 },
        };
        D2D1_BRUSH_PROPERTIES bp = {
            .opacity   = 1.0f,
            .transform = { ._11 = 1.0f, ._22 = 1.0f },
        };
        ID2D1LinearGradientBrush* lgb = nullptr;
        hr                            = rt->lpVtbl->CreateLinearGradientBrush ( rt, &lgbp, &bp, gsc, &lgb );
        if ( SUCCEEDED ( hr ) && lgb )
        {
            D2D1_ROUNDED_RECT rr = { { x, y, x + w, y + h }, rad, rad };
            ID2D1RenderTarget_FillRoundedRectangle ( rt, &rr, (ID2D1Brush*) lgb );
            SAFE_RELEASE ( lgb );
        }
        SAFE_RELEASE ( gsc );
    }
}

void ui_fill_gradient_round_rect (
    UiRenderer*  r,
    float        x,
    float        y,
    float        w,
    float        h,
    float        rad,
    D2D1_COLOR_F top_col,
    D2D1_COLOR_F bot_col
)
{
    ui_fill_linear_gradient_round_rect ( r, x, y, w, h, rad, x, y, x, y + h, top_col, bot_col );
}

void ui_draw_round_rect ( UiRenderer* r, float x, float y, float w, float h, float rad, D2D1_COLOR_F col, float stroke )
{
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_ROUNDED_RECT rr = { { x, y, x + w, y + h }, rad, rad };
    ID2D1RenderTarget_DrawRoundedRectangle (
        (ID2D1RenderTarget*) r->d2d_ctx,
        &rr,
        (ID2D1Brush*) r->brush,
        stroke,
        nullptr
    );
}

void ui_draw_line ( UiRenderer* r, float x1, float y1, float x2, float y2, D2D1_COLOR_F col, float stroke )
{
    if ( !r || !r->d2d_ctx )
        return;
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_POINT_2F p1 = { x1, y1 };
    D2D1_POINT_2F p2 = { x2, y2 };
    ID2D1RenderTarget_DrawLine ( (ID2D1RenderTarget*) r->d2d_ctx, p1, p2, (ID2D1Brush*) r->brush, stroke, nullptr );
}

void ui_fill_circle ( UiRenderer* r, float cx, float cy, float rad, D2D1_COLOR_F col )
{
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_ELLIPSE el = { { cx, cy }, rad, rad };
    ID2D1RenderTarget_FillEllipse ( (ID2D1RenderTarget*) r->d2d_ctx, &el, (ID2D1Brush*) r->brush );
}

void ui_draw_circle_stroke ( UiRenderer* r, float cx, float cy, float rad, D2D1_COLOR_F col, float stroke )
{
    if ( !r || !r->d2d_ctx )
        return;
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_ELLIPSE el = { { cx, cy }, rad, rad };
    ID2D1RenderTarget_DrawEllipse ( (ID2D1RenderTarget*) r->d2d_ctx, &el, (ID2D1Brush*) r->brush, stroke, nullptr );
}

void ui_draw_ring_progress (
    UiRenderer*  r,
    float        cx,
    float        cy,
    float        rad,
    float        stroke,
    float        progress,
    D2D1_COLOR_F track_col,
    D2D1_COLOR_F arc_col
)
{
    if ( !r || !r->d2d_ctx || !r->d2d_factory )
        return;
    ID2D1RenderTarget* rt = (ID2D1RenderTarget*) r->d2d_ctx;

    // Background track
    ID2D1SolidColorBrush_SetColor ( r->brush, &track_col );
    D2D1_ELLIPSE el = { { cx, cy }, rad, rad };
    ID2D1RenderTarget_DrawEllipse ( rt, &el, (ID2D1Brush*) r->brush, stroke, nullptr );

    if ( progress <= 0.002f )
        return;
    if ( progress >= 0.998f )
    {
        ID2D1SolidColorBrush_SetColor ( r->brush, &arc_col );
        ID2D1RenderTarget_DrawEllipse ( rt, &el, (ID2D1Brush*) r->brush, stroke, nullptr );
        return;
    }

    ID2D1Factory*      base_fac = (ID2D1Factory*) r->d2d_factory;
    ID2D1PathGeometry* geo      = nullptr;
    if ( FAILED ( ID2D1Factory_CreatePathGeometry ( base_fac, &geo ) ) || !geo )
        return;
    ID2D1GeometrySink* sink = nullptr;
    if ( SUCCEEDED ( ID2D1PathGeometry_Open ( geo, &sink ) ) && sink )
    {
        float            start_ang = -3.14159265f * 0.5f;
        float            sweep     = progress * 6.28318530f;
        float            end_ang   = start_ang + sweep;
        D2D1_POINT_2F    p0        = { cx + rad * cosf ( start_ang ), cy + rad * sinf ( start_ang ) };
        D2D1_POINT_2F    p1        = { cx + rad * cosf ( end_ang ), cy + rad * sinf ( end_ang ) };
        D2D1_ARC_SEGMENT arc       = {
            .point          = p1,
            .size           = { rad, rad },
            .rotationAngle  = 0.0f,
            .sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE,
            .arcSize        = ( progress > 0.5f ) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL,
        };
        ID2D1GeometrySink_BeginFigure ( sink, p0, D2D1_FIGURE_BEGIN_HOLLOW );
        ID2D1GeometrySink_AddArc ( sink, &arc );
        ID2D1GeometrySink_EndFigure ( sink, D2D1_FIGURE_END_OPEN );
        ID2D1GeometrySink_Close ( sink );
        SAFE_RELEASE ( sink );

        ID2D1StrokeStyle*            style = nullptr;
        D2D1_STROKE_STYLE_PROPERTIES ssp   = {
            .startCap   = D2D1_CAP_STYLE_ROUND,
            .endCap     = D2D1_CAP_STYLE_ROUND,
            .dashCap    = D2D1_CAP_STYLE_ROUND,
            .lineJoin   = D2D1_LINE_JOIN_ROUND,
            .miterLimit = 1.0f,
            .dashStyle  = D2D1_DASH_STYLE_SOLID,
            .dashOffset = 0.0f,
        };
        ID2D1Factory_CreateStrokeStyle ( base_fac, &ssp, nullptr, 0, &style );
        ID2D1SolidColorBrush_SetColor ( r->brush, &arc_col );
        ID2D1RenderTarget_DrawGeometry ( rt, (ID2D1Geometry*) geo, (ID2D1Brush*) r->brush, stroke, style );
        SAFE_RELEASE ( style );
    }
    SAFE_RELEASE ( geo );
}

void ui_draw_server_vector ( UiRenderer* r, float cx, float cy, D2D1_COLOR_F col )
{
    if ( !r || !r->d2d_ctx )
        return;
    // Three sleek horizontal server rack bars with status dots
    float        bw = 16.0f, bh = 4.2f, gap = 2.6f;
    float        total_h = bh * 3.0f + gap * 2.0f;
    float        x       = cx - bw * 0.5f;
    float        y       = cy - total_h * 0.5f;
    D2D1_COLOR_F bar_col = { col.r, col.g, col.b, col.a * 0.92f };
    D2D1_COLOR_F dot_col = { 0.12f, 0.08f, 0.22f, 0.55f };
    for ( int i = 0; i < 3; ++i )
    {
        float by = y + i * ( bh + gap );
        ui_fill_round_rect ( r, x, by, bw, bh, 1.8f, bar_col );
        ui_fill_circle ( r, x + bw - 3.0f, by + bh * 0.5f, 1.15f, dot_col );
    }
}

static void svg_skip_sep ( const char** p )
{
    while ( **p == ' ' || **p == '\t' || **p == '\r' || **p == '\n' || **p == ',' )
        ++( *p );
}

static bool svg_read_num ( const char** p, float* out )
{
    svg_skip_sep ( p );
    if ( !**p )
        return false;
    char* end = nullptr;
    float v   = strtof ( *p, &end );
    if ( end == *p )
        return false;
    *p   = end;
    *out = v;
    return true;
}

static bool svg_read_flag ( const char** p, int* out )
{
    svg_skip_sep ( p );
    if ( **p == '0' || **p == '1' )
    {
        *out = ( **p - '0' );
        ++( *p );
        return true;
    }
    return false;
}

static void ui_fill_svg_path ( UiRenderer* r, const char* d, float ox, float oy, float scale, D2D1_COLOR_F col )
{
    if ( !r || !r->d2d_ctx || !r->d2d_factory || !d || !d[ 0 ] )
        return;
    ID2D1Factory*      base_fac = (ID2D1Factory*) r->d2d_factory;
    ID2D1PathGeometry* geo      = nullptr;
    if ( FAILED ( ID2D1Factory_CreatePathGeometry ( base_fac, &geo ) ) || !geo )
        return;
    ID2D1GeometrySink* sink = nullptr;
    if ( SUCCEEDED ( ID2D1PathGeometry_Open ( geo, &sink ) ) && sink )
    {
        ID2D1GeometrySink_SetFillMode ( sink, D2D1_FILL_MODE_WINDING );
        const char* p  = d;
        float       cx = 0.0f, cy = 0.0f, sx = 0.0f, sy = 0.0f;
        bool        fig_open = false;
        char        cmd      = 0;

        for ( ;; )
        {
            svg_skip_sep ( &p );
            if ( !*p )
                break;
            if ( ( *p >= 'A' && *p <= 'Z' ) || ( *p >= 'a' && *p <= 'z' ) )
            {
                cmd = *p++;
            }
            if ( cmd == 'Z' || cmd == 'z' )
            {
                if ( fig_open )
                {
                    ID2D1GeometrySink_EndFigure ( sink, D2D1_FIGURE_END_CLOSED );
                    fig_open = false;
                }
                cx  = sx;
                cy  = sy;
                cmd = 0;
                continue;
            }
            if ( cmd == 'M' || cmd == 'm' )
            {
                float x = 0.0f, y = 0.0f;
                if ( !svg_read_num ( &p, &x ) || !svg_read_num ( &p, &y ) )
                    break;
                if ( cmd == 'm' )
                {
                    x += cx;
                    y += cy;
                }
                if ( fig_open )
                    ID2D1GeometrySink_EndFigure ( sink, D2D1_FIGURE_END_CLOSED );
                D2D1_POINT_2F pt = { ox + x * scale, oy + y * scale };
                ID2D1GeometrySink_BeginFigure ( sink, pt, D2D1_FIGURE_BEGIN_FILLED );
                cx = sx = x;
                cy = sy  = y;
                fig_open = true;
                cmd      = ( cmd == 'M' ) ? 'L' : 'l';
            }
            else if ( cmd == 'L' || cmd == 'l' )
            {
                float x = 0.0f, y = 0.0f;
                if ( !svg_read_num ( &p, &x ) || !svg_read_num ( &p, &y ) )
                    break;
                if ( cmd == 'l' )
                {
                    x += cx;
                    y += cy;
                }
                D2D1_POINT_2F pt = { ox + x * scale, oy + y * scale };
                ID2D1GeometrySink_AddLine ( sink, pt );
                cx = x;
                cy = y;
            }
            else if ( cmd == 'H' || cmd == 'h' )
            {
                float x = 0.0f;
                if ( !svg_read_num ( &p, &x ) )
                    break;
                if ( cmd == 'h' )
                    x += cx;
                D2D1_POINT_2F pt = { ox + x * scale, oy + cy * scale };
                ID2D1GeometrySink_AddLine ( sink, pt );
                cx = x;
            }
            else if ( cmd == 'V' || cmd == 'v' )
            {
                float y = 0.0f;
                if ( !svg_read_num ( &p, &y ) )
                    break;
                if ( cmd == 'v' )
                    y += cy;
                D2D1_POINT_2F pt = { ox + cx * scale, oy + y * scale };
                ID2D1GeometrySink_AddLine ( sink, pt );
                cy = y;
            }
            else if ( cmd == 'C' || cmd == 'c' )
            {
                float x1 = 0, y1 = 0, x2 = 0, y2 = 0, x = 0, y = 0;
                if ( !svg_read_num ( &p, &x1 ) || !svg_read_num ( &p, &y1 ) || !svg_read_num ( &p, &x2 )
                     || !svg_read_num ( &p, &y2 ) || !svg_read_num ( &p, &x ) || !svg_read_num ( &p, &y ) )
                    break;
                if ( cmd == 'c' )
                {
                    x1 += cx;
                    y1 += cy;
                    x2 += cx;
                    y2 += cy;
                    x += cx;
                    y += cy;
                }
                D2D1_BEZIER_SEGMENT bz = {
                    .point1 = { ox + x1 * scale, oy + y1 * scale },
                    .point2 = { ox + x2 * scale, oy + y2 * scale },
                    .point3 = { ox + x * scale, oy + y * scale },
                };
                ID2D1GeometrySink_AddBezier ( sink, &bz );
                cx = x;
                cy = y;
            }
            else if ( cmd == 'A' || cmd == 'a' )
            {
                float rx = 0, ry = 0, rot = 0, x = 0, y = 0;
                int   large = 0, sweep = 0;
                if ( !svg_read_num ( &p, &rx ) || !svg_read_num ( &p, &ry ) || !svg_read_num ( &p, &rot )
                     || !svg_read_flag ( &p, &large ) || !svg_read_flag ( &p, &sweep ) || !svg_read_num ( &p, &x )
                     || !svg_read_num ( &p, &y ) )
                    break;
                if ( cmd == 'a' )
                {
                    x += cx;
                    y += cy;
                }
                D2D1_ARC_SEGMENT arc = {
                    .point          = { ox + x * scale, oy + y * scale },
                    .size           = { fabsf ( rx ) * scale, fabsf ( ry ) * scale },
                    .rotationAngle  = rot,
                    .sweepDirection = sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                    .arcSize        = large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL,
                };
                ID2D1GeometrySink_AddArc ( sink, &arc );
                cx = x;
                cy = y;
            }
            else
            {
                break;
            }
        }
        if ( fig_open )
        {
            ID2D1GeometrySink_EndFigure ( sink, D2D1_FIGURE_END_CLOSED );
        }
        ID2D1GeometrySink_Close ( sink );
        SAFE_RELEASE ( sink );

        ID2D1SolidColorBrush_SetColor ( r->brush, &col );
        ID2D1RenderTarget_FillGeometry (
            (ID2D1RenderTarget*) r->d2d_ctx,
            (ID2D1Geometry*) geo,
            (ID2D1Brush*) r->brush,
            nullptr
        );
    }
    SAFE_RELEASE ( geo );
}

void ui_draw_gdrive_logo ( UiRenderer* r, float cx, float cy, float size, float alpha )
{
    // Official Google Drive (2020+) 6-facet multicolor vector logo (viewBox 0 0 87.3 78)
    float scale = size / 87.3f;
    float ox    = cx - size * 0.5f;
    float oy    = cy - ( 78.0f * scale ) * 0.5f;
    ui_fill_svg_path (
        r,
        "m6.6 66.85 3.85 6.65c.8 1.4 1.95 2.5 3.3 3.3L27.5 53H0c0 1.55.4 3.1 1.2 4.5z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.000f, 0.400f, 0.855f, alpha }
    ); // #0066DA
    ui_fill_svg_path (
        r,
        "M43.65 25 29.9 1.2c-1.35.8-2.5 1.9-3.3 3.3l-25.4 44A9.06 9.06 0 0 0 0 53h27.5z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.000f, 0.675f, 0.278f, alpha }
    ); // #00AC47
    ui_fill_svg_path (
        r,
        "M73.55 76.8c1.35-.8 2.5-1.9 3.3-3.3l1.6-2.75L86.1 57.5c.8-1.4 1.2-2.95 1.2-4.5H59.798l5.852 11.5z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.918f, 0.263f, 0.208f, alpha }
    ); // #EA4335
    ui_fill_svg_path (
        r,
        "M43.65 25 57.4 1.2C56.05.4 54.5 0 52.9 0H34.4c-1.6 0-3.15.45-4.5 1.2z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.000f, 0.514f, 0.176f, alpha }
    ); // #00832D
    ui_fill_svg_path (
        r,
        "M59.8 53H27.5L13.75 76.8c1.35.8 2.9 1.2 4.5 1.2h50.8c1.6 0 3.15-.45 4.5-1.2z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.149f, 0.518f, 0.988f, alpha }
    ); // #2684FC
    ui_fill_svg_path (
        r,
        "m73.4 26.5-12.7-22c-.8-1.4-1.95-2.5-3.3-3.3L43.65 25 59.8 53h27.45c0-1.55-.4-3.1-1.2-4.5z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 1.000f, 0.729f, 0.000f, alpha }
    ); // #FFBA00
}

void ui_draw_onedrive_logo ( UiRenderer* r, float cx, float cy, float size, float alpha )
{
    // Official Microsoft OneDrive (Fluent) 4-layer vector cloud logo (viewBox 0 0 256 165)
    float scale = size / 256.0f;
    float ox    = cx - size * 0.5f;
    float oy    = cy - ( 165.0f * scale ) * 0.5f;
    ui_fill_svg_path (
        r,
        "m154.66 110.682 52.842-50.534c-10.976-42.8-54.57-68.597-97.37-57.62a80 80 0 0 0-46.952 33.51c.817-.02 91.48 "
        "74.644 91.48 74.644",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.012f, 0.392f, 0.722f, alpha }
    ); // #0364B8
    ui_fill_svg_path (
        r,
        "m97.618 45.552-.002.009a63.7 63.7 0 0 0-33.619-9.543c-.274 0-.544.017-.818.02C27.852 36.476-.432 65.47.005 "
        "100.798a63.97 63.97 0 0 0 11.493 35.798l79.165-9.915 60.694-48.94z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.000f, 0.471f, 0.831f, alpha }
    ); // #0078D4
    ui_fill_svg_path (
        r,
        "M207.502 60.148a53 53 0 0 0-3.51-.131 51.8 51.8 0 0 0-20.61 4.254l-.002-.005-32.022 13.475 35.302 43.607 "
        "63.11 15.341c13.62-25.283 4.164-56.82-21.12-70.44a52 52 0 0 0-21.148-6.1",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.078f, 0.565f, 0.875f, alpha }
    ); // #1490DF
    ui_fill_svg_path (
        r,
        "M11.498 136.596a63.91 63.91 0 0 0 52.5 27.417h139.994a51.99 51.99 0 0 0 45.778-27.323l-98.413-58.95z",
        ox,
        oy,
        scale,
        (D2D1_COLOR_F) { 0.157f, 0.659f, 0.918f, alpha }
    ); // #28A8EA
}

void ui_draw_text (
    UiRenderer*                r,
    IDWriteTextFormat*         tf,
    const char*                utf8,
    float                      x,
    float                      y,
    float                      w,
    float                      h,
    D2D1_COLOR_F               col,
    DWRITE_TEXT_ALIGNMENT      align,
    DWRITE_PARAGRAPH_ALIGNMENT valign
)
{
    if ( !tf || !utf8 || !utf8[ 0 ] )
        return;
    wchar_t* wtxt = sv_utf8_to_wide ( utf8 );
    if ( !wtxt )
        return;
    IDWriteTextFormat_SetTextAlignment ( tf, align );
    IDWriteTextFormat_SetParagraphAlignment ( tf, valign );
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_RECT_F rc = { x, y, x + w, y + h };
    ID2D1RenderTarget_DrawText (
        (ID2D1RenderTarget*) r->d2d_ctx,
        wtxt,
        (UINT32) wcslen ( wtxt ),
        tf,
        &rc,
        (ID2D1Brush*) r->brush,
        D2D1_DRAW_TEXT_OPTIONS_CLIP,
        DWRITE_MEASURING_MODE_NATURAL
    );
    free ( wtxt );
}

void ui_draw_icon_ex (
    UiRenderer*        r,
    IDWriteTextFormat* tf,
    wchar_t            glyph,
    float              x,
    float              y,
    float              w,
    float              h,
    D2D1_COLOR_F       col,
    float              angle_deg
)
{
    if ( !r || !r->d2d_ctx )
        return;
    if ( !tf )
        tf = r->tf_icon;
    if ( !tf )
        return;
    ID2D1RenderTarget* rt      = (ID2D1RenderTarget*) r->d2d_ctx;
    D2D1_MATRIX_3X2_F  prev_xf = { ._11 = 1.0f, ._22 = 1.0f };
    bool               rotated = ( fabsf ( angle_deg ) > 0.05f );
    if ( rotated )
    {
        ID2D1RenderTarget_GetTransform ( rt, &prev_xf );
        float             rad = angle_deg * 0.0174532925f;
        float             c = cosf ( rad ), s = sinf ( rad );
        float             cx = x + w * 0.5f, cy = y + h * 0.5f;
        D2D1_MATRIX_3X2_F rot = {
            ._11 = c,
            ._12 = s,
            ._21 = -s,
            ._22 = c,
            ._31 = cx - cx * c + cy * s,
            ._32 = cy - cx * s - cy * c,
        };
        ID2D1RenderTarget_SetTransform ( rt, &rot );
    }
    wchar_t buf[ 2 ] = { glyph, L'\0' };
    IDWriteTextFormat_SetTextAlignment ( tf, DWRITE_TEXT_ALIGNMENT_CENTER );
    IDWriteTextFormat_SetParagraphAlignment ( tf, DWRITE_PARAGRAPH_ALIGNMENT_CENTER );
    ID2D1SolidColorBrush_SetColor ( r->brush, &col );
    D2D1_RECT_F rc = { x, y, x + w, y + h };
    ID2D1RenderTarget_DrawText (
        rt,
        buf,
        1,
        tf,
        &rc,
        (ID2D1Brush*) r->brush,
        D2D1_DRAW_TEXT_OPTIONS_NONE,
        DWRITE_MEASURING_MODE_NATURAL
    );
    if ( rotated )
    {
        ID2D1RenderTarget_SetTransform ( rt, &prev_xf );
    }
}

void ui_draw_icon ( UiRenderer* r, wchar_t glyph, float x, float y, float w, float h, D2D1_COLOR_F col )
{
    ui_draw_icon_ex ( r, r->tf_icon, glyph, x, y, w, h, col, 0.0f );
}

void ui_push_clip ( UiRenderer* r, float x, float y, float w, float h )
{
    D2D1_RECT_F clip = { x, y, x + w, y + h };
    ID2D1RenderTarget_PushAxisAlignedClip ( (ID2D1RenderTarget*) r->d2d_ctx, &clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE );
}

void ui_pop_clip ( UiRenderer* r )
{
    ID2D1RenderTarget_PopAxisAlignedClip ( (ID2D1RenderTarget*) r->d2d_ctx );
}
