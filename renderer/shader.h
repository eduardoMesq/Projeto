// Wrapper do renderer para expor a classe Shader no namespace renderer.
// Mantém o resto do código independente do cabeçalho base do shader.
#pragma once
#include <shader_m.h>

// Wrapper do renderer para expor a classe Shader no namespace renderer.
namespace renderer {
    using ::Shader;
}
