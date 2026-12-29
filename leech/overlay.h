// Text in the top left corner, in a tiny built-in bitmap font.
#pragma once

#include <GLES3/gl3.h>

#include <cstdint>
#include <string_view>
#include <vector>

struct TextBitmap {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // 255 where there is ink, row 0 at the top
};

// Lines end with '\n'. Lower case looks like upper case; characters the font
// lacks are left blank.
TextBitmap rasterize(std::string_view text);

class Overlay {
public:
    // Needs a current GLES3 context, which must outlive this.
    Overlay();
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    void set_text(std::string_view text);

    // Draws over what is there already.
    void draw(int target_width, int target_height);

private:
    GLuint program_ = 0;
    GLuint texture_ = 0;
    GLint rect_ = -1;
    int width_ = 0;
    int height_ = 0;
};
