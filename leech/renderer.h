// Draws decoded DMA-BUF frames with EGL and GLES3, without copying them.
#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <string>

#include "common/protocol.h"
#include "leech/decoder.h"

class Renderer {
public:
    // Needs a current GLES3 context on an EGL display, which must outlive this.
    // Throws if the driver lacks DMA-BUF import.
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // The DRM device the context renders on; decode there so frames can be shared.
    std::string render_node() const;

    void set_format(int bit_depth, proto::ColorMatrix matrix, bool full_range);

    // Makes this AV_PIX_FMT_DRM_PRIME frame the current one. Returns false,
    // keeping the previous frame, if it cannot be imported.
    bool set_frame(AVFramePtr frame);

    // Draws the current frame, or black, as large as fits without distortion.
    void draw(int target_width, int target_height);

private:
    EGLImageKHR import_plane(int layer, int width, int height) const;

    EGLDisplay display_;
    PFNEGLCREATEIMAGEKHRPROC create_image_;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image_;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_texture_;

    GLuint program_ = 0;
    GLuint vertex_array_ = 0;
    GLuint textures_[2] = {};  // luma, chroma
    GLint to_rgb_ = -1;
    GLint offset_ = -1;
    GLint sample_scale_ = -1;
    GLint chroma_shift_ = -1;

    AVFramePtr frame_;
    GLsync frame_read_ = nullptr;  // signals when the GPU has finished reading frame_
};
