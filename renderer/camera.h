// Wrapper do renderer para expor a câmara no namespace renderer.
// Evita espalhar includes do cabeçalho principal da câmara por todo o projeto.
#pragma once
#include <camera.h>

// Exposição da câmara no namespace renderer.
namespace renderer {
    using ::Camera;
}
