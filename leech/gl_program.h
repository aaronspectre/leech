#pragma once

#include <GLES3/gl3.h>

// Compiles and links a shader program. Throws if the driver refuses it.
GLuint make_program(const char* vertex_source, const char* fragment_source);
