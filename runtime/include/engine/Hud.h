#pragma once
#include "engine/Math.h"     // Vec3
#include "engine/Renderer.h" // Image
#include <string>

namespace engine {

// ---- HUD overlay drawing ----------------------------------------------------
// Immediate-mode 2D drawing straight into a rendered Image (display-space
// RGB, nominally 0..1 per channel, row 0 = top). Intended to be called after
// SoftwareRenderer::render() (or on any Image) to stamp a heads-up display
// on top of the 3D frame. All functions are clipping-safe: coordinates may
// be negative or past the edges, and nothing is written outside the image.
//
// Text uses a procedural 5x7 bitmap font (no font files, no assets):
// uppercase A-Z, digits 0-9, space, and basic punctuation
//   . , ! ? : ; ' " - + / \ ( ) [ ] < > = * # % & _ |
// Lowercase letters are mapped to uppercase. Any other byte (including
// UTF-8 lead/continuation bytes) draws as a hollow box. '\n' starts a new
// line (8*scale pixels below, back at the starting x); '\r' is ignored.
//
// `scale` is the size of one font pixel in image pixels; values < 1 are
// treated as 1. Each glyph cell is 6*scale wide (5 pixels + 1 spacing) and
// 7*scale tall.

// Pixel width of the widest line of `text` at `scale` (0 for empty text).
// Trailing spacing after the last glyph of a line is not counted.
int hudTextWidth(const std::string& text, int scale);

// Draw `text` with its top-left corner at (x, y), overwriting pixels with
// `color` (no blending). For a drop shadow, draw once in a dark color at
// (x+scale, y+scale) and again in the foreground color at (x, y).
void drawHudText(Image& image, int x, int y, const std::string& text,
                 int scale, Vec3 color);

// Alpha-blended filled rectangle: dst = dst*(1-alpha) + color*alpha.
// `alpha` is clamped to [0, 1]; non-positive width/height draws nothing.
void drawHudPanel(Image& image, int x, int y, int width, int height,
                  Vec3 color, float alpha);

} // namespace engine
