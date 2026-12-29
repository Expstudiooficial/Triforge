#include "engine/Hud.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace engine {
namespace {

// 5x7 glyphs, one byte per row (top to bottom), bit 4 = leftmost pixel.
using Glyph = std::array<std::uint8_t, 7>;

constexpr Glyph kBox = {0b11111, 0b10001, 0b10001, 0b10001,
                        0b10001, 0b10001, 0b11111};

const std::pair<char, Glyph> kGlyphs[] = {
    {'A', {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'B', {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},
    {'C', {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}},
    {'D', {0b11100, 0b10010, 0b10001, 0b10001, 0b10001, 0b10010, 0b11100}},
    {'E', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}},
    {'F', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'G', {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111}},
    {'H', {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'I', {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'J', {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}},
    {'K', {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}},
    {'L', {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}},
    {'M', {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}},
    {'N', {0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001}},
    {'O', {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'P', {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'Q', {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}},
    {'R', {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}},
    {'S', {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'T', {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'U', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'V', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},
    {'W', {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b10101, 0b01010}},
    {'X', {0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b01010, 0b10001}},
    {'Y', {0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'Z', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}},
    {'0', {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}},
    {'1', {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'2', {0b01110, 0b10001, 0b00001, 0b00110, 0b01000, 0b10000, 0b11111}},
    {'3', {0b11111, 0b00010, 0b00100, 0b00010, 0b00001, 0b10001, 0b01110}},
    {'4', {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}},
    {'5', {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}},
    {'6', {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110}},
    {'7', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}},
    {'8', {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}},
    {'9', {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100}},
    {' ', {0, 0, 0, 0, 0, 0, 0}},
    {'.', {0, 0, 0, 0, 0, 0b01100, 0b01100}},
    {',', {0, 0, 0, 0, 0b01100, 0b00100, 0b01000}},
    {'!', {0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0, 0b00100}},
    {'?', {0b01110, 0b10001, 0b00001, 0b00110, 0b00100, 0, 0b00100}},
    {':', {0, 0b01100, 0b01100, 0, 0b01100, 0b01100, 0}},
    {';', {0, 0b01100, 0b01100, 0, 0b01100, 0b00100, 0b01000}},
    {'\'', {0b00100, 0b00100, 0b01000, 0, 0, 0, 0}},
    {'"', {0b01010, 0b01010, 0b01010, 0, 0, 0, 0}},
    {'-', {0, 0, 0, 0b01110, 0, 0, 0}},
    {'+', {0, 0b00100, 0b00100, 0b01110, 0b00100, 0b00100, 0}},
    {'/', {0b00001, 0b00010, 0b00010, 0b00100, 0b01000, 0b01000, 0b10000}},
    {'\\', {0b10000, 0b01000, 0b01000, 0b00100, 0b00010, 0b00010, 0b00001}},
    {'(', {0b00010, 0b00100, 0b01000, 0b01000, 0b01000, 0b00100, 0b00010}},
    {')', {0b01000, 0b00100, 0b00010, 0b00010, 0b00010, 0b00100, 0b01000}},
    {'[', {0b01110, 0b01000, 0b01000, 0b01000, 0b01000, 0b01000, 0b01110}},
    {']', {0b01110, 0b00010, 0b00010, 0b00010, 0b00010, 0b00010, 0b01110}},
    {'<', {0b00010, 0b00100, 0b01000, 0b10000, 0b01000, 0b00100, 0b00010}},
    {'>', {0b01000, 0b00100, 0b00010, 0b00001, 0b00010, 0b00100, 0b01000}},
    {'=', {0, 0, 0b11111, 0, 0b11111, 0, 0}},
    {'*', {0, 0b10101, 0b01110, 0b11111, 0b01110, 0b10101, 0}},
    {'#', {0b01010, 0b01010, 0b11111, 0b01010, 0b11111, 0b01010, 0b01010}},
    {'%', {0b11001, 0b11010, 0b00010, 0b00100, 0b01000, 0b01011, 0b10011}},
    {'&', {0b01100, 0b10010, 0b10100, 0b01000, 0b10101, 0b10010, 0b01101}},
    {'_', {0, 0, 0, 0, 0, 0, 0b11111}},
    {'|', {0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},
};

const Glyph& glyphFor(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (const auto& [ch, glyph] : kGlyphs)
        if (ch == c) return glyph;
    return kBox;
}

int clampScale(int scale) { return scale < 1 ? 1 : scale; }

} // namespace

int hudTextWidth(const std::string& text, int scale) {
    scale = clampScale(scale);
    int widest = 0;
    int lineChars = 0;
    for (char c : text) {
        if (c == '\n') {
            widest = std::max(widest, lineChars);
            lineChars = 0;
        } else if (c != '\r') {
            ++lineChars;
        }
    }
    widest = std::max(widest, lineChars);
    if (widest == 0) return 0;
    return widest * 6 * scale - scale; // no trailing spacing
}

void drawHudText(Image& image, int x, int y, const std::string& text,
                 int scale, Vec3 color) {
    if (image.width <= 0 || image.height <= 0) return;
    scale = clampScale(scale);
    int cursorX = x;
    int cursorY = y;
    for (char c : text) {
        if (c == '\n') {
            cursorX = x;
            cursorY += 8 * scale;
            continue;
        }
        if (c == '\r') continue;
        const Glyph& glyph = glyphFor(c);
        for (int row = 0; row < 7; ++row) {
            const std::uint8_t bits = glyph[static_cast<std::size_t>(row)];
            if (bits == 0) continue;
            for (int col = 0; col < 5; ++col) {
                if ((bits & (1u << (4 - col))) == 0) continue;
                const int px = cursorX + col * scale;
                const int py = cursorY + row * scale;
                for (int dy = 0; dy < scale; ++dy) {
                    const int yy = py + dy;
                    if (yy < 0 || yy >= image.height) continue;
                    for (int dx = 0; dx < scale; ++dx) {
                        const int xx = px + dx;
                        if (xx < 0 || xx >= image.width) continue;
                        image.at(xx, yy) = color;
                    }
                }
            }
        }
        cursorX += 6 * scale;
    }
}

void drawHudPanel(Image& image, int x, int y, int width, int height,
                  Vec3 color, float alpha) {
    if (image.width <= 0 || image.height <= 0 || width <= 0 || height <= 0)
        return;
    const float a = clampf(alpha, 0.0f, 1.0f);
    if (a <= 0.0f) return;
    const int x0 = std::max(x, 0);
    const int y0 = std::max(y, 0);
    const int x1 = std::min(x + width, image.width);
    const int y1 = std::min(y + height, image.height);
    for (int yy = y0; yy < y1; ++yy) {
        for (int xx = x0; xx < x1; ++xx) {
            Vec3& dst = image.at(xx, yy);
            dst = dst * (1.0f - a) + color * a;
        }
    }
}

} // namespace engine
