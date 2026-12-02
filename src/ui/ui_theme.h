#pragma once

#include <d2d1_1.h>
#include <stdbool.h>

typedef struct UiPalette {
    bool is_dark;
    D2D1_COLOR_F layer_bg;        // Main content area over Mica
    D2D1_COLOR_F card_bg;         // Card surface
    D2D1_COLOR_F card_hover;
    D2D1_COLOR_F card_border;
    D2D1_COLOR_F nav_hover;
    D2D1_COLOR_F nav_active;
    D2D1_COLOR_F accent;          // WinUI 3 Accent (#60CDFF dark / #005FB8 light)
    D2D1_COLOR_F accent_hover;
    D2D1_COLOR_F accent_text;     // Text on accent button
    D2D1_COLOR_F text_primary;
    D2D1_COLOR_F text_secondary;
    D2D1_COLOR_F text_tertiary;
    D2D1_COLOR_F ctrl_bg;
    D2D1_COLOR_F ctrl_hover;
    D2D1_COLOR_F ctrl_border;
    D2D1_COLOR_F success;
    D2D1_COLOR_F warning;
    D2D1_COLOR_F danger;
    D2D1_COLOR_F badge_bg;
    D2D1_COLOR_F scrollbar_thumb;
    COLORREF edit_bg_rgb;
    COLORREF edit_fg_rgb;
} UiPalette;

static inline UiPalette ui_get_palette(bool dark) {
    if (dark) {
        return (UiPalette){
            .is_dark = true,
            .layer_bg = {0.125f, 0.125f, 0.135f, 0.68f},
            .card_bg = {1.0f, 1.0f, 1.0f, 0.055f},
            .card_hover = {1.0f, 1.0f, 1.0f, 0.088f},
            .card_border = {1.0f, 1.0f, 1.0f, 0.09f},
            .nav_hover = {1.0f, 1.0f, 1.0f, 0.06f},
            .nav_active = {1.0f, 1.0f, 1.0f, 0.09f},
            .accent = {0.376f, 0.804f, 1.0f, 1.0f},       // #60CDFF
            .accent_hover = {0.46f, 0.84f, 1.0f, 1.0f},
            .accent_text = {0.0f, 0.0f, 0.0f, 1.0f},
            .text_primary = {1.0f, 1.0f, 1.0f, 0.96f},
            .text_secondary = {1.0f, 1.0f, 1.0f, 0.72f},
            .text_tertiary = {1.0f, 1.0f, 1.0f, 0.48f},
            .ctrl_bg = {1.0f, 1.0f, 1.0f, 0.075f},
            .ctrl_hover = {1.0f, 1.0f, 1.0f, 0.12f},
            .ctrl_border = {1.0f, 1.0f, 1.0f, 0.12f},
            .success = {0.42f, 0.84f, 0.55f, 1.0f},
            .warning = {1.0f, 0.78f, 0.28f, 1.0f},
            .danger = {1.0f, 0.45f, 0.45f, 1.0f},
            .badge_bg = {0.376f, 0.804f, 1.0f, 0.16f},
            .scrollbar_thumb = {1.0f, 1.0f, 1.0f, 0.28f},
            .edit_bg_rgb = RGB(38, 38, 42),
            .edit_fg_rgb = RGB(244, 244, 246),
        };
    }
    return (UiPalette){
        .is_dark = false,
        .layer_bg = {0.985f, 0.988f, 0.995f, 0.78f},
        .card_bg = {1.0f, 1.0f, 1.0f, 0.82f},
        .card_hover = {0.96f, 0.97f, 0.99f, 0.92f},
        .card_border = {0.0f, 0.0f, 0.0f, 0.075f},
        .nav_hover = {0.0f, 0.0f, 0.0f, 0.04f},
        .nav_active = {0.0f, 0.0f, 0.0f, 0.06f},
        .accent = {0.0f, 0.373f, 0.722f, 1.0f},          // #005FB8
        .accent_hover = {0.05f, 0.43f, 0.78f, 1.0f},
        .accent_text = {1.0f, 1.0f, 1.0f, 1.0f},
        .text_primary = {0.08f, 0.09f, 0.11f, 0.94f},
        .text_secondary = {0.25f, 0.27f, 0.31f, 0.82f},
        .text_tertiary = {0.42f, 0.44f, 0.49f, 0.72f},
        .ctrl_bg = {1.0f, 1.0f, 1.0f, 0.85f},
        .ctrl_hover = {0.95f, 0.96f, 0.98f, 0.95f},
        .ctrl_border = {0.0f, 0.0f, 0.0f, 0.12f},
        .success = {0.06f, 0.49f, 0.18f, 1.0f},
        .warning = {0.68f, 0.44f, 0.0f, 1.0f},
        .danger = {0.77f, 0.17f, 0.15f, 1.0f},
        .badge_bg = {0.0f, 0.373f, 0.722f, 0.12f},
        .scrollbar_thumb = {0.0f, 0.0f, 0.0f, 0.24f},
        .edit_bg_rgb = RGB(255, 255, 255),
        .edit_fg_rgb = RGB(24, 26, 30),
    };
}
