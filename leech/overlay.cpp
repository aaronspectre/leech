#include "leech/overlay.h"

#include <algorithm>
#include <array>

#include "leech/gl_program.h"

namespace {

constexpr int kGlyphWidth = 5, kGlyphHeight = 7;
constexpr int kCellWidth = kGlyphWidth + 1, kCellHeight = kGlyphHeight + 2;
constexpr int kPadding = 3;

// The renderer uses texture units 0 and 1.
constexpr int kTextureUnit = 2;

struct Glyph {
    char character;
    std::array<uint8_t, kGlyphHeight> rows;  // top to bottom, leftmost pixel in bit 4
};

constexpr Glyph kFont[] = {
    {'0', {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}},
    {'1', {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'2', {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111}},
    {'3', {0b11111, 0b00010, 0b00100, 0b00010, 0b00001, 0b10001, 0b01110}},
    {'4', {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}},
    {'5', {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}},
    {'6', {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110}},
    {'7', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}},
    {'8', {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}},
    {'9', {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100}},
    {'A', {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'B', {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},
    {'C', {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}},
    {'D', {0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110}},
    {'E', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}},
    {'F', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'G', {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111}},
    {'H', {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'I', {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'J', {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}},
    {'K', {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}},
    {'L', {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}},
    {'M', {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}},
    {'N', {0b10001, 0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001}},
    {'O', {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'P', {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'Q', {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}},
    {'R', {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}},
    {'S', {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'T', {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'U', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'V', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},
    {'W', {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b10101, 0b01010}},
    {'X', {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}},
    {'Y', {0b10001, 0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100}},
    {'Z', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}},
    {'.', {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b01100, 0b01100}},
    {'-', {0b00000, 0b00000, 0b00000, 0b11111, 0b00000, 0b00000, 0b00000}},
};

const Glyph* find_glyph(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    const auto glyph = std::ranges::find(kFont, c, &Glyph::character);
    return glyph == std::end(kFont) ? nullptr : glyph;
}

// rect is left, top, width and height in clip space.
constexpr const char* kVertexShader = R"(#version 300 es
uniform vec4 rect;
out highp vec2 uv;
void main() {
    uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    gl_Position = vec4(rect.x + uv.x * rect.z, rect.y - uv.y * rect.w, 0.0, 1.0);
}
)";

// White on translucent black, with premultiplied alpha.
constexpr const char* kFragmentShader = R"(#version 300 es
precision mediump float;
uniform sampler2D ink;
in highp vec2 uv;
out vec4 color;
void main() {
    float covered = texture(ink, uv).r;
    color = vec4(vec3(covered), mix(0.65, 1.0, covered));
}
)";

}  // namespace

TextBitmap rasterize(std::string_view text) {
    int columns = 0, rows = 1, column = 0;
    for (const char c : text) {
        column = c == '\n' ? 0 : column + 1;
        rows += c == '\n';
        columns = std::max(columns, column);
    }
    TextBitmap bitmap;
    bitmap.width = columns * kCellWidth + 2 * kPadding;
    bitmap.height = rows * kCellHeight + 2 * kPadding;
    bitmap.pixels.resize(static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height));

    int x = kPadding, y = kPadding;
    for (const char c : text) {
        if (c == '\n') {
            x = kPadding;
            y += kCellHeight;
            continue;
        }
        if (const Glyph* glyph = find_glyph(c)) {
            for (int row = 0; row < kGlyphHeight; ++row) {
                for (int i = 0; i < kGlyphWidth; ++i) {
                    if (glyph->rows[static_cast<size_t>(row)] >> (kGlyphWidth - 1 - i) & 1) {
                        bitmap.pixels[static_cast<size_t>((y + row) * bitmap.width + x + i)] = 255;
                    }
                }
            }
        }
        x += kCellWidth;
    }
    return bitmap;
}

Overlay::Overlay() : program_(make_program(kVertexShader, kFragmentShader)) {
    rect_ = glGetUniformLocation(program_, "rect");
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "ink"), kTextureUnit);
    glGenTextures(1, &texture_);
    glActiveTexture(GL_TEXTURE0 + kTextureUnit);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

Overlay::~Overlay() {
    glDeleteTextures(1, &texture_);
    glDeleteProgram(program_);
}

void Overlay::set_text(std::string_view text) {
    const TextBitmap bitmap = rasterize(text);
    width_ = bitmap.width;
    height_ = bitmap.height;
    glActiveTexture(GL_TEXTURE0 + kTextureUnit);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width_, height_, 0, GL_RED, GL_UNSIGNED_BYTE,
                 bitmap.pixels.data());
}

void Overlay::draw(int target_width, int target_height) {
    if (width_ == 0) return;
    // Whole multiples keep the pixels sharp: 3 at 1440p.
    const int scale = std::max(1, target_height / 480);
    const float x = 2.0f * static_cast<float>(scale) / static_cast<float>(target_width);
    const float y = 2.0f * static_cast<float>(scale) / static_cast<float>(target_height);
    constexpr float kMargin = 4;

    glViewport(0, 0, target_width, target_height);
    glUseProgram(program_);
    glUniform4f(rect_, -1 + kMargin * x, 1 - kMargin * y, static_cast<float>(width_) * x,
                static_cast<float>(height_) * y);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND);
}
