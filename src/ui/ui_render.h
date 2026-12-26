#pragma once

#include "ui_theme.h"

// clang-format off
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
// clang-format on

typedef struct IDCompositionVisual IDCompositionVisual;
typedef struct IDCompositionTarget IDCompositionTarget;
typedef struct IDCompositionDevice IDCompositionDevice;

typedef struct UiBitmap
{
    ID2D1Bitmap* bmp;
    float        w;
    float        h;
} UiBitmap;

typedef struct UiRenderer
{
    HWND  hwnd;
    float dpi_scale;
    UINT  px_w;
    UINT  px_h;

    ID3D11Device*    d3d_device;
    IDXGIDevice*     dxgi_device;
    IDXGISwapChain1* swap_chain;

    ID2D1Factory1*        d2d_factory;
    ID2D1Device*          d2d_device;
    ID2D1DeviceContext*   d2d_ctx;
    ID2D1Bitmap1*         target_bmp;
    ID2D1SolidColorBrush* brush;

    IDWriteFactory*    dw_factory;
    IDWriteTextFormat* tf_page_title;
    IDWriteTextFormat* tf_title;
    IDWriteTextFormat* tf_hero_title;
    IDWriteTextFormat* tf_heading;
    IDWriteTextFormat* tf_body;
    IDWriteTextFormat* tf_body_bold;
    IDWriteTextFormat* tf_caption;
    IDWriteTextFormat* tf_caption_bold;
    IDWriteTextFormat* tf_icon;
    IDWriteTextFormat* tf_icon_lg;

    IWICImagingFactory* wic_factory;

    IDCompositionDevice* dcomp_dev;
    IDCompositionTarget* dcomp_target;
    IDCompositionVisual* dcomp_visual;
} UiRenderer;

bool  ui_renderer_init ( UiRenderer* r, HWND hwnd, float dpi_scale );
void  ui_renderer_free ( UiRenderer* r );
bool  ui_renderer_resize ( UiRenderer* r, UINT px_w, UINT px_h, float dpi_scale );
void  ui_renderer_apply_mica ( HWND hwnd, bool dark_mode );
void  ui_renderer_set_locale ( UiRenderer* r, const wchar_t* locale, const wchar_t* font_family );
float ui_measure_text_width ( UiRenderer* r, IDWriteTextFormat* tf, const char* utf8 );

bool ui_renderer_begin ( UiRenderer* r );
void ui_renderer_end ( UiRenderer* r );

// Image / EXE icon loading and rounded rendering
bool ui_load_bitmap_file ( UiRenderer* r, const char* utf8_path, UiBitmap* out );
bool ui_load_exe_icon_bitmap ( UiRenderer* r, const char* utf8_path, UiBitmap* out );
bool ui_load_app_icon_bitmap ( UiRenderer* r, UiBitmap* out );
void ui_bitmap_free ( UiBitmap* ub );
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
);
void ui_draw_bitmap_hq ( UiRenderer* r, const UiBitmap* ub, float x, float y, float w, float h );

// Drawing primitives in DIPs
void ui_fill_round_rect ( UiRenderer* r, float x, float y, float w, float h, float rad, D2D1_COLOR_F col );
void ui_fill_gradient_round_rect (
    UiRenderer*  r,
    float        x,
    float        y,
    float        w,
    float        h,
    float        rad,
    D2D1_COLOR_F top_col,
    D2D1_COLOR_F bot_col
);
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
);
void ui_draw_round_rect (
    UiRenderer*  r,
    float        x,
    float        y,
    float        w,
    float        h,
    float        rad,
    D2D1_COLOR_F col,
    float        stroke
);
void ui_draw_line ( UiRenderer* r, float x1, float y1, float x2, float y2, D2D1_COLOR_F col, float stroke );
void ui_fill_circle ( UiRenderer* r, float cx, float cy, float rad, D2D1_COLOR_F col );
void ui_draw_circle_stroke ( UiRenderer* r, float cx, float cy, float rad, D2D1_COLOR_F col, float stroke );
void ui_draw_ring_progress (
    UiRenderer*  r,
    float        cx,
    float        cy,
    float        rad,
    float        stroke,
    float        progress,
    D2D1_COLOR_F track_col,
    D2D1_COLOR_F arc_col
);
void ui_draw_server_vector ( UiRenderer* r, float cx, float cy, D2D1_COLOR_F col );
void ui_draw_gdrive_logo ( UiRenderer* r, float cx, float cy, float size, float alpha );
void ui_draw_onedrive_logo ( UiRenderer* r, float cx, float cy, float size, float alpha );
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
);
void ui_draw_icon ( UiRenderer* r, wchar_t glyph, float x, float y, float w, float h, D2D1_COLOR_F col );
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
);
void ui_push_clip ( UiRenderer* r, float x, float y, float w, float h );
void ui_pop_clip ( UiRenderer* r );
