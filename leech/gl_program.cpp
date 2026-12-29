#include "leech/gl_program.h"

#include <stdexcept>
#include <string>

namespace {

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

}  // namespace

GLuint make_program(const char* vertex_source, const char* fragment_source) {
    const GLuint program = glCreateProgram();
    for (const GLuint shader :
         {compile(GL_VERTEX_SHADER, vertex_source), compile(GL_FRAGMENT_SHADER, fragment_source)}) {
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) throw std::runtime_error("shader program does not link");
    return program;
}
