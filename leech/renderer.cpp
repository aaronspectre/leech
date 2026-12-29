#include "leech/renderer.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext_drm.h>
}
#include <drm_fourcc.h>

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "common/log.h"

namespace {

// One triangle that covers the viewport. Row 0 of the image is at the top.
constexpr const char* kVertexShader = R"(#version 300 es
out highp vec2 uv;
void main() {
    vec2 corner = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = vec2(corner.x, 1.0 - corner.y);
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr const char* kFragmentShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
uniform sampler2D luma;
uniform sampler2D chroma;
uniform mat3 to_rgb;
uniform vec3 offset;
uniform float sample_scale;
uniform float chroma_shift;
in vec2 uv;
out vec4 color;
void main() {
    vec3 yuv = vec3(texture(luma, uv).r, texture(chroma, uv + vec2(chroma_shift, 0.0)).rg);
    color = vec4(to_rgb * (yuv * sample_scale - offset), 1.0);
}
)";

bool has_extension(const char* list, std::string_view name) {
    for (std::string_view rest = list ? list : ""; !rest.empty();) {
        const size_t end = std::min(rest.find(' '), rest.size());
        if (rest.substr(0, end) == name) return true;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return false;
}

GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char message[1024] = "";
        glGetShaderInfoLog(shader, sizeof(message), nullptr, message);
        throw std::runtime_error(std::string("shader does not compile: ") + message);
    }
    return shader;
}

GLuint link_program() {
    const GLuint program = glCreateProgram();
    for (const GLuint shader : {compile(GL_VERTEX_SHADER, kVertexShader),
                                compile(GL_FRAGMENT_SHADER, kFragmentShader)}) {
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) throw std::runtime_error("shader program does not link");
    return program;
}

}  // namespace

Renderer::Renderer()
    : display_(eglGetCurrentDisplay()),
      create_image_(reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"))),
      destroy_image_(
          reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"))),
      image_target_texture_(reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
          eglGetProcAddress("glEGLImageTargetTexture2DOES"))) {
    if (display_ == EGL_NO_DISPLAY) throw std::runtime_error("the window has no EGL display");
    const char* extensions = eglQueryString(display_, EGL_EXTENSIONS);
    for (const char* name :
         {"EGL_EXT_image_dma_buf_import", "EGL_EXT_image_dma_buf_import_modifiers"}) {
        if (!has_extension(extensions, name)) {
            throw std::runtime_error(std::string("the graphics driver lacks ") + name);
        }
    }

    program_ = link_program();
    to_rgb_ = glGetUniformLocation(program_, "to_rgb");
    offset_ = glGetUniformLocation(program_, "offset");
    sample_scale_ = glGetUniformLocation(program_, "sample_scale");
    chroma_shift_ = glGetUniformLocation(program_, "chroma_shift");
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "luma"), 0);
    glUniform1i(glGetUniformLocation(program_, "chroma"), 1);

    glGenVertexArrays(1, &vertex_array_);
    glBindVertexArray(vertex_array_);
    glGenTextures(2, textures_);
    for (int i = 0; i < 2; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, textures_[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glClearColor(0, 0, 0, 1);
}

Renderer::~Renderer() {
    glDeleteSync(frame_read_);
    glDeleteTextures(2, textures_);
    glDeleteVertexArrays(1, &vertex_array_);
    glDeleteProgram(program_);
}

std::string Renderer::render_node() const {
    const auto query_display = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(
        eglGetProcAddress("eglQueryDisplayAttribEXT"));
    const auto query_device = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(
        eglGetProcAddress("eglQueryDeviceStringEXT"));
    EGLAttrib device = 0;
    if (query_display && query_device && query_display(display_, EGL_DEVICE_EXT, &device)) {
        const char* node =
            query_device(reinterpret_cast<EGLDeviceEXT>(device), EGL_DRM_RENDER_NODE_FILE_EXT);
        if (node) return node;
    }
    throw std::runtime_error("the window is not drawn by a GPU");
}

void Renderer::set_format(int bit_depth, proto::ColorMatrix matrix, bool full_range) {
    float kr = 0.2126f, kb = 0.0722f;
    if (matrix == proto::ColorMatrix::Bt601) kr = 0.299f, kb = 0.114f;
    if (matrix == proto::ColorMatrix::Bt2020) kr = 0.2627f, kb = 0.0593f;
    const float kg = 1 - kr - kb;

    // Everything below is relative to the largest code value, 255 or 1023.
    const float max = static_cast<float>((1 << bit_depth) - 1);
    const float step = static_cast<float>(1 << (bit_depth - 8));
    const float luma_gain = full_range ? 1 : max / (219 * step);
    const float chroma_gain = full_range ? 1 : max / (224 * step);
    const float offset[3] = {full_range ? 0 : 16 * step / max, 128 * step / max, 128 * step / max};

    // Columns are the contributions of Y, Cb and Cr.
    const float to_rgb[9] = {
        luma_gain, luma_gain, luma_gain,
        0, -2 * kb * (1 - kb) / kg * chroma_gain, 2 * (1 - kb) * chroma_gain,
        2 * (1 - kr) * chroma_gain, -2 * kr * (1 - kr) / kg * chroma_gain, 0,
    };
    glUniformMatrix3fv(to_rgb_, 1, GL_FALSE, to_rgb);
    glUniform3fv(offset_, 1, offset);
    // P010 keeps its 10 bits at the top of a 16-bit sample.
    glUniform1f(sample_scale_, bit_depth == 10 ? 65535.0f / (1023 * 64) : 1);
}

EGLImageKHR Renderer::import_plane(int layer_index, int width, int height) const {
    const auto* drm = reinterpret_cast<const AVDRMFrameDescriptor*>(frame_->data[0]);
    if (layer_index >= drm->nb_layers || drm->layers[layer_index].nb_planes != 1) return EGL_NO_IMAGE_KHR;
    const AVDRMLayerDescriptor& layer = drm->layers[layer_index];
    const AVDRMPlaneDescriptor& plane = layer.planes[0];
    const AVDRMObjectDescriptor& object = drm->objects[plane.object_index];

    std::vector<EGLint> attributes{
        EGL_WIDTH, width,
        EGL_HEIGHT, height,
        EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint>(layer.format),
        EGL_DMA_BUF_PLANE0_FD_EXT, object.fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, static_cast<EGLint>(plane.offset),
        EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(plane.pitch),
    };
    if (object.format_modifier != DRM_FORMAT_MOD_INVALID) {
        attributes.insert(attributes.end(), {
            EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, static_cast<EGLint>(object.format_modifier & 0xFFFFFFFF),
            EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, static_cast<EGLint>(object.format_modifier >> 32),
        });
    }
    attributes.push_back(EGL_NONE);
    return create_image_(display_, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attributes.data());
}

bool Renderer::set_frame(AVFramePtr frame) {
    // Until the GPU has read the old frame, the decoder must not reuse its surface.
    if (frame_read_) {
        glClientWaitSync(frame_read_, GL_SYNC_FLUSH_COMMANDS_BIT, 1'000'000'000);
        glDeleteSync(frame_read_);
        frame_read_ = nullptr;
    }

    std::swap(frame_, frame);
    const int width = frame_->width;
    const int height = frame_->height;
    const EGLImageKHR images[2] = {import_plane(0, width, height),
                                   import_plane(1, (width + 1) / 2, (height + 1) / 2)};
    const bool ok = images[0] != EGL_NO_IMAGE_KHR && images[1] != EGL_NO_IMAGE_KHR;
    if (ok) {
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
            image_target_texture_(GL_TEXTURE_2D, images[i]);
        }
        // Chroma samples sit on even luma columns, not between columns as GL assumes.
        glUniform1f(chroma_shift_, 0.5f / static_cast<float>(width));
    } else {
        log_line("cannot import a decoded frame: EGL error {:#x}", eglGetError());
        std::swap(frame_, frame);
    }
    // The textures keep the buffers alive.
    for (const EGLImageKHR image : images) {
        if (image != EGL_NO_IMAGE_KHR) destroy_image_(display_, image);
    }
    return ok;
}

void Renderer::draw(int target_width, int target_height) {
    glViewport(0, 0, target_width, target_height);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!frame_) return;

    const float scale = std::min(static_cast<float>(target_width) / static_cast<float>(frame_->width),
                                 static_cast<float>(target_height) / static_cast<float>(frame_->height));
    const int width = static_cast<int>(static_cast<float>(frame_->width) * scale + 0.5f);
    const int height = static_cast<int>(static_cast<float>(frame_->height) * scale + 0.5f);
    glViewport((target_width - width) / 2, (target_height - height) / 2, width, height);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glDeleteSync(frame_read_);
    frame_read_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}
