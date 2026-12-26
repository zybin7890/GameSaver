#pragma once

#include <d2d1_1.h>
#include <stdbool.h>

typedef struct UiPalette
{
    bool         is_dark;
    D2D1_COLOR_F layer_bg;     // Main content area over Mica
    D2D1_COLOR_F layer_border; // Subtle 1px content layer edge
    D2D1_COLOR_F card_bg;      // Card surface
    D2D1_COLOR_F card_hover;
    D2D1_COLOR_F card_border;
    D2D1_COLOR_F divider;
    D2D1_COLOR_F nav_hover;
    D2D1_COLOR_F nav_active;
    D2D1_COLOR_F accent; // WinUI 3 Accent (#60CDFF dark / #005FB8 light)
    D2D1_COLOR_F accent_hover;
    D2D1_COLOR_F accent_text; // Text on accent button
    D2D1_COLOR_F text_primary;
    D2D1_COLOR_F text_secondary;
    D2D1_COLOR_F text_tertiary;
    D2D1_COLOR_F ctrl_bg;
    D2D1_COLOR_F ctrl_hover;
    D2D1_COLOR_F ctrl_press;
    D2D1_COLOR_F ctrl_border;
    D2D1_COLOR_F success;
    D2D1_COLOR_F success_bg;
    D2D1_COLOR_F warning;
    D2D1_COLOR_F warning_bg;
    D2D1_COLOR_F danger;
    D2D1_COLOR_F danger_bg;
    D2D1_COLOR_F badge_bg;
    D2D1_COLOR_F neutral_pill_bg;
    D2D1_COLOR_F scrollbar_thumb;
    COLORREF     edit_bg_rgb;
    COLORREF     edit_fg_rgb;
} UiPalette;

static inline D2D1_COLOR_F ui_lerp_color ( D2D1_COLOR_F a, D2D1_COLOR_F b, float t )
{
    if ( t <= 0.0f )
        return a;
    if ( t >= 1.0f )
        return b;
    return (D2D1_COLOR_F) {
        a.r + ( b.r - a.r ) * t,
        a.g + ( b.g - a.g ) * t,
        a.b + ( b.b - a.b ) * t,
        a.a + ( b.a - a.a ) * t,
    };
}

static inline UiPalette ui_get_palette ( bool dark )
{
    if ( dark )
    {
        return (UiPalette) {
            .is_dark         = true,
            .layer_bg        = { 0.165f, 0.168f, 0.180f, 0.42f },
            .layer_border    = { 1.0f, 1.0f, 1.0f, 0.065f },
            .card_bg         = { 1.0f, 1.0f, 1.0f, 0.052f },
            .card_hover      = { 1.0f, 1.0f, 1.0f, 0.082f },
            .card_border     = { 1.0f, 1.0f, 1.0f, 0.085f },
            .divider         = { 1.0f, 1.0f, 1.0f, 0.08f },
            .nav_hover       = { 1.0f, 1.0f, 1.0f, 0.045f },
            .nav_active      = { 1.0f, 1.0f, 1.0f, 0.068f },
            .accent          = { 0.376f, 0.804f, 1.0f, 1.0f }, // #60CDFF
            .accent_hover    = { 0.46f, 0.84f, 1.0f, 1.0f },
            .accent_text     = { 0.0f, 0.0f, 0.0f, 1.0f },
            .text_primary    = { 1.0f, 1.0f, 1.0f, 0.98f },
            .text_secondary  = { 1.0f, 1.0f, 1.0f, 0.78f },
            .text_tertiary   = { 1.0f, 1.0f, 1.0f, 0.54f },
            .ctrl_bg         = { 1.0f, 1.0f, 1.0f, 0.061f },
            .ctrl_hover      = { 1.0f, 1.0f, 1.0f, 0.092f },
            .ctrl_press      = { 1.0f, 1.0f, 1.0f, 0.035f },
            .ctrl_border     = { 1.0f, 1.0f, 1.0f, 0.094f },
            .success         = { 0.424f, 0.796f, 0.373f, 1.0f }, // #6CCB5F
            .success_bg      = { 0.424f, 0.796f, 0.373f, 0.16f },
            .warning         = { 0.988f, 0.882f, 0.0f, 1.0f }, // #FCE100
            .warning_bg      = { 0.988f, 0.882f, 0.0f, 0.14f },
            .danger          = { 1.0f, 0.600f, 0.643f, 1.0f }, // #FF99A4
            .danger_bg       = { 1.0f, 0.600f, 0.643f, 0.16f },
            .badge_bg        = { 0.376f, 0.804f, 1.0f, 0.14f },
            .neutral_pill_bg = { 1.0f, 1.0f, 1.0f, 0.075f },
            .scrollbar_thumb = { 1.0f, 1.0f, 1.0f, 0.28f },
            .edit_bg_rgb     = RGB ( 38, 38, 42 ),
            .edit_fg_rgb     = RGB ( 244, 244, 246 ),
        };
    }
    return (UiPalette) {
        .is_dark         = false,
        .layer_bg        = { 1.0f, 1.0f, 1.0f, 0.56f },
        .layer_border    = { 0.0f, 0.0f, 0.0f, 0.06f },
        .card_bg         = { 1.0f, 1.0f, 1.0f, 0.72f },
        .card_hover      = { 1.0f, 1.0f, 1.0f, 0.88f },
        .card_border     = { 0.0f, 0.0f, 0.0f, 0.065f },
        .divider         = { 0.0f, 0.0f, 0.0f, 0.08f },
        .nav_hover       = { 0.0f, 0.0f, 0.0f, 0.038f },
        .nav_active      = { 0.0f, 0.0f, 0.0f, 0.055f },
        .accent          = { 0.0f, 0.373f, 0.722f, 1.0f }, // #005FB8
        .accent_hover    = { 0.05f, 0.43f, 0.78f, 1.0f },
        .accent_text     = { 1.0f, 1.0f, 1.0f, 1.0f },
        .text_primary    = { 0.0f, 0.0f, 0.0f, 0.89f },
        .text_secondary  = { 0.0f, 0.0f, 0.0f, 0.62f },
        .text_tertiary   = { 0.0f, 0.0f, 0.0f, 0.45f },
        .ctrl_bg         = { 1.0f, 1.0f, 1.0f, 0.72f },
        .ctrl_hover      = { 0.96f, 0.97f, 0.99f, 0.90f },
        .ctrl_press      = { 0.92f, 0.93f, 0.95f, 0.80f },
        .ctrl_border     = { 0.0f, 0.0f, 0.0f, 0.11f },
        .success         = { 0.059f, 0.482f, 0.059f, 1.0f }, // #0F7B0F
        .success_bg      = { 0.059f, 0.482f, 0.059f, 0.10f },
        .warning         = { 0.616f, 0.365f, 0.0f, 1.0f }, // #9D5D00
        .warning_bg      = { 0.616f, 0.365f, 0.0f, 0.10f },
        .danger          = { 0.769f, 0.169f, 0.110f, 1.0f }, // #C42B1C
        .danger_bg       = { 0.769f, 0.169f, 0.110f, 0.10f },
        .badge_bg        = { 0.0f, 0.373f, 0.722f, 0.12f },
        .neutral_pill_bg = { 0.0f, 0.0f, 0.0f, 0.05f },
        .scrollbar_thumb = { 0.0f, 0.0f, 0.0f, 0.24f },
        .edit_bg_rgb     = RGB ( 255, 255, 255 ),
        .edit_fg_rgb     = RGB ( 24, 26, 30 ),
    };
}

static inline UiPalette ui_lerp_palette ( const UiPalette* light, const UiPalette* dark, float t )
{
    if ( t <= 0.001f )
        return *light;
    if ( t >= 0.999f )
        return *dark;
    UiPalette p       = ( t >= 0.5f ) ? *dark : *light;
    p.layer_bg        = ui_lerp_color ( light->layer_bg, dark->layer_bg, t );
    p.layer_border    = ui_lerp_color ( light->layer_border, dark->layer_border, t );
    p.card_bg         = ui_lerp_color ( light->card_bg, dark->card_bg, t );
    p.card_hover      = ui_lerp_color ( light->card_hover, dark->card_hover, t );
    p.card_border     = ui_lerp_color ( light->card_border, dark->card_border, t );
    p.divider         = ui_lerp_color ( light->divider, dark->divider, t );
    p.nav_hover       = ui_lerp_color ( light->nav_hover, dark->nav_hover, t );
    p.nav_active      = ui_lerp_color ( light->nav_active, dark->nav_active, t );
    p.accent          = ui_lerp_color ( light->accent, dark->accent, t );
    p.accent_hover    = ui_lerp_color ( light->accent_hover, dark->accent_hover, t );
    p.accent_text     = ui_lerp_color ( light->accent_text, dark->accent_text, t );
    p.text_primary    = ui_lerp_color ( light->text_primary, dark->text_primary, t );
    p.text_secondary  = ui_lerp_color ( light->text_secondary, dark->text_secondary, t );
    p.text_tertiary   = ui_lerp_color ( light->text_tertiary, dark->text_tertiary, t );
    p.ctrl_bg         = ui_lerp_color ( light->ctrl_bg, dark->ctrl_bg, t );
    p.ctrl_hover      = ui_lerp_color ( light->ctrl_hover, dark->ctrl_hover, t );
    p.ctrl_press      = ui_lerp_color ( light->ctrl_press, dark->ctrl_press, t );
    p.ctrl_border     = ui_lerp_color ( light->ctrl_border, dark->ctrl_border, t );
    p.success         = ui_lerp_color ( light->success, dark->success, t );
    p.success_bg      = ui_lerp_color ( light->success_bg, dark->success_bg, t );
    p.warning         = ui_lerp_color ( light->warning, dark->warning, t );
    p.warning_bg      = ui_lerp_color ( light->warning_bg, dark->warning_bg, t );
    p.danger          = ui_lerp_color ( light->danger, dark->danger, t );
    p.danger_bg       = ui_lerp_color ( light->danger_bg, dark->danger_bg, t );
    p.badge_bg        = ui_lerp_color ( light->badge_bg, dark->badge_bg, t );
    p.neutral_pill_bg = ui_lerp_color ( light->neutral_pill_bg, dark->neutral_pill_bg, t );
    p.scrollbar_thumb = ui_lerp_color ( light->scrollbar_thumb, dark->scrollbar_thumb, t );
    return p;
}
