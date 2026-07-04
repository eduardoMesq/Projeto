// Aplicação principal do visualizador 3D.
// Responsabilidades: inicializar GLFW/OpenGL, carregar a cena e o humano, gerir input,
// desenhar a interface 2D, calcular o caminho até aos destinos da lista e manter
// a navegação/câmara no edifício.

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

// Bibliotecas padrão C++.
#include <iostream>
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <limits>
#include <queue>
#include <unordered_map>
#include <vector>
#include <string>
#include <cctype>

// Bibliotecas POSIX para obter o diretório de trabalho atual (getcwd).
#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

// Bibliotecas POSIX para verificar a existência de ficheiros (stat).
#include <sys/stat.h>

// Bibliotecas do projeto.
#include "renderer/shader.h"
#include "renderer/camera.h"
#include "renderer/obj_loader.h"
#include "renderer/auth_ui.h"
#include "renderer/ui_overlay.h"

// Constantes globais.
static const unsigned int SCR_WIDTH = 1280;
static const unsigned int SCR_HEIGHT = 720;

// Estado global da câmara e timing (deltaTime) para movimento consistente.
static renderer::Camera camera(glm::vec3(0.0f, 0.8f, 4.0f));
static float deltaTime = 0.0f;
static float lastFrame = 0.0f;

// Dimensões reais do framebuffer (em monitores HiDPI podem diferir do tamanho da janela).
static int gFramebufferWidth = (int)SCR_WIDTH;
static int gFramebufferHeight = (int)SCR_HEIGHT;

// Estado do rato para mouse-look.
static bool firstMouse = true;
static float lastX = (float)SCR_WIDTH * 0.5f;
static float lastY = (float)SCR_HEIGHT * 0.5f;
static float gOrbitYaw = YAW;
static float gOrbitPitch = -15.0f;

// Rotação do modelo (yaw em torno do eixo Y) controlada por teclado.
static float gModelYawRad = 0.0f;

// Estado do humano em espaço do modelo (antes da transformacao global da cena).
// O Humano_Final.obj foi exportado com coordenadas diferentes do humano original no teste.obj.
// Este offset reposiciona-o no ponto de arranque esperado dentro da cena.
static glm::vec3 gHumanLocalPos(6.583974f, 1.754510f, 29.803274f);
static bool gHumanLocalPosInit = false;
static float gHumanYawDeg = 0.0f;
static float gCameraHeightOffset = 0.0f;
// Ajuste da orientação do humano novo para alinhar a sua frente com o eixo de marcha.
static const float gHumanHeadingOffsetDeg = 90.0f;
static bool gFirstPersonMode = false;
static bool gUiListOpen = false;
static bool gUiLogoutRequested = false;
static float gUiListScroll = 0.0f;
static const std::array<const char*, 40> gUiItems = {
    "6.01", "6.02", "6.03", "6.04", "6.05",
    "6.06", "6.07", "6.08", "6.09", "6.10",
    "6.11", "6.12", "6.13", "6.14", "6.15",
    "6.16", "6.17", "6.18", "6.19", "6.20",
    "6.26", "6.27", "Bar" , "Casa de Banho Piso 0",
    "Casa de Banho Piso 1 - lado direito" , "Casa de Banho Piso 1 - lado esquerdo",
    "Casa de Banho Piso 2 - lado direito" , "Casa de Banho Piso 2 - lado esquerdo",
    "Casa de Banho Piso 3 - lado direito" , "Casa de Banho Piso 3 - lado esquerdo",
    "Gabinetes Piso 2" , "Gabinetes Piso 3 - lado direito" , "Gabinetes Piso 3 - lado esquerdo",
    "Instituto de Telecomunicações" 
};

// Estruturas de dados para colisão e pathfinding.
struct CollisionTri {
    glm::vec3 a;
    glm::vec3 b;
    glm::vec3 c;
    glm::vec3 normal;
    float planeD = 0.0f;
    glm::vec2 minXZ{0.0f, 0.0f};
    glm::vec2 maxXZ{0.0f, 0.0f};
    bool walkable = false;
};

// Estrutura de dados para a grelha de colisão, que divide o espaço em células para acelerar a pesquisa de triângulos próximos.
struct CollisionGrid {
    float cellSize = 0.75f;
    glm::vec2 origin{0.0f, 0.0f};
    std::unordered_map<std::int64_t, std::vector<std::size_t>> cells;
};

// Variáveis globais para a grelha de colisão e triângulos.
static std::vector<CollisionTri> gCollisionTris;
static std::vector<std::uint32_t> gCollisionTriMarks;
static std::uint32_t gCollisionQueryStamp = 1;
static CollisionGrid gCollisionGrid;
static bool gCollisionInit = false;

// Estruturas de dados para pathfinding, incluindo contexto de pesquisa, células, registros e nós abertos.
struct PathSearchContext {
    float cellSize = 0.75f;
    glm::vec2 origin{0.0f, 0.0f};
    glm::vec2 minXZ{0.0f, 0.0f};
    glm::vec2 maxXZ{0.0f, 0.0f};
    float minAllowedY = 0.0f;
    float maxAllowedY = 0.0f;
    float searchRadius = 0.0f;
    float stepHeight = 0.45f;
};

// Estrutura de dados para representar uma célula no grid de pathfinding.
struct PathCell {
    bool walkable = false;
    float floorY = 0.0f;
};

// Estrutura de dados para armazenar informações sobre cada célula durante a pesquisa de caminho.
struct PathRecord {
    float g = std::numeric_limits<float>::max();
    float f = std::numeric_limits<float>::max();
    int parentX = 0;
    int parentZ = 0;
    float floorY = 0.0f;
    bool closed = false;
    bool opened = false;
};

// Estrutura de dados para representar um nó aberto na pesquisa A*.
struct PathOpenNode {
    int cellX = 0;
    int cellZ = 0;
    float g = 0.0f;
    float f = 0.0f;
};

// Functor para comparar nós abertos com base no valor f (custo total estimado) para a fila de prioridade.
struct PathOpenCompare {
    bool operator()(const PathOpenNode& a, const PathOpenNode& b) const {
        return a.f > b.f;
    }
};

// Estrutura de dados para armazenar informações sobre um modelo OBJ carregado, incluindo limites da malha e material.
struct TransparentDrawItem {
    const LoadedObjModel* obj = nullptr;
    MeshBounds worldBounds;
    float dist2 = 0.0f;
};

// Variáveis globais para o estado do pathfinding, incluindo contexto, células, registros e nós abertos.
static std::vector<glm::vec3> gActivePathPoints;
static std::string gActivePathTargetName;
static bool gActivePathValid = false;
static glm::vec3 gHumanBaseLocalCache(0.0f);
static float gHumanHeightCache = 0.0f;
static float gHumanEyeHeightCache = 0.0f;
static bool gHumanGeometryCacheReady = false;

// Funções auxiliares para callbacks do GLFW e utilitários de geometria e pathfinding.
static void framebuffer_size_callback(GLFWwindow* /*window*/, int width, int height) {
    gFramebufferWidth = std::max(1, width);
    gFramebufferHeight = std::max(1, height);
    glViewport(0, 0, gFramebufferWidth, gFramebufferHeight);
}

// Mouse-look: o deslocamento do cursor ajusta yaw/pitch da câmara.
// Em alguns ambientes, ao capturar o cursor, podem acontecer "saltos" grandes de posição
// (por ex. ao trocar de foco). Para evitar rotação descontrolada:
// - resetamos firstMouse quando a janela ganha foco/entra
// - ignoramos offsets exagerados (clamp)
static float clampAbs(float v, float maxAbs) {
    if (v > maxAbs) return maxAbs;
    if (v < -maxAbs) return -maxAbs;
    return v;
}

// Callback do GLFW para movimento do rato, ajustando a orientação da câmara com base na posição do cursor.
static void mouse_callback(GLFWwindow* window, double xpos, double ypos) {
    if (gUiListOpen) {
        firstMouse = true;
        return;
    } // Se a UI estiver aberta, não processamos o movimento do rato para a câmara.
    if (glfwGetWindowAttrib(window, GLFW_FOCUSED) == 0) {
        firstMouse = true;
        return;
    } // Se a janela não estiver focada, não processamos o movimento do rato para a câmara.
    float x = (float)xpos;
    float y = (float)ypos;
    if (firstMouse) {
        lastX = x;
        lastY = y;
        firstMouse = false;
    } // Se for o primeiro movimento do rato, inicializamos lastX/lastY para evitar saltos. 
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) != GLFW_PRESS) {
        lastX = x;
        lastY = y;
        return;
    } // Se o botão direito do rato não estiver pressionado, não processamos o movimento do rato para a câmara.
    float xoffset = x - lastX;
    float yoffset = lastY - y; // invertido: y maior no ecrã significa olhar para baixo
    lastX = x;
    lastY = y;
    // Limitar offsets por evento para evitar saltos enormes (ex.: ao ganhar foco).
    xoffset = clampAbs(xoffset, 75.0f);
    yoffset = clampAbs(yoffset, 75.0f);
    gOrbitYaw += xoffset * camera.MouseSensitivity;
    gOrbitPitch += yoffset * camera.MouseSensitivity;
    gOrbitPitch = std::max(-75.0f, std::min(75.0f, gOrbitPitch));
}

// Scroll: ajusta o FOV (zoom) da câmara.
static void scroll_callback(GLFWwindow* /*window*/, double /*xoffset*/, double yoffset) {
    if (gUiListOpen) {
        gUiListScroll -= static_cast<float>(yoffset) * 28.0f;
        return;
    }
    camera.ProcessMouseScroll((float)yoffset);
}

// Ao entrar na janela, reinicia o estado do rato para não haver "salto".
static void cursor_enter_callback(GLFWwindow* /*window*/, int entered) {
    if (entered) {
        firstMouse = true;
    }
}

// Ao ganhar/perder foco, reinicia o estado do rato.
static void window_focus_callback(GLFWwindow* /*window*/, int focused) {
    (void)focused;
    firstMouse = true;
}

// Callback global de erros do GLFW (útil em WSL quando falta DISPLAY/Wayland).
static void glfw_error_callback(int error, const char* description) {
    std::cerr << "[GLFW] Erro " << error << ": " << (description ? description : "(sem descrição)") << std::endl;
}

// Funções auxiliares para verificar a existência de ficheiros, obter o diretório de trabalho atual, 
// converter strings para minúsculas, extrair nomes base de objetos, verificar se um ponto está dentro de um triângulo ou AABB, 
// normalizar planos, extrair planos do frustum, verificar se uma AABB está dentro do frustum, transformar limites de malha, 
// unir limites e construir a grelha de colisão.
static bool fileExists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

// Função auxiliar para obter o diretório de trabalho atual, com suporte a plataformas Unix e Apple.
static std::string getCurrentWorkingDir() {
#if defined(__unix__) || defined(__APPLE__)
    char buf[4096];
    if (getcwd(buf, sizeof(buf)) != nullptr) {
        return std::string(buf);
    }
    return std::string("(getcwd falhou)");
#else
    return std::string("(CWD indisponível nesta plataforma)");
#endif
}

// Função auxiliar para converter uma string para minúsculas.
static std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c){ return (char)std::tolower(c); });
    return out;
}

// Função auxiliar para extrair o nome base de um objeto, removendo qualquer prefixo de namespace (separado por "::").
static std::string baseObjectName(const std::string& name) {
    size_t pos = name.find("::");
    if (pos == std::string::npos) return name;
    return name.substr(0, pos);
}

// Função auxiliar para verificar se um ponto está dentro de um triângulo no plano XZ usando coordenadas barycêntricas.
static bool pointInTriangleXZ(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
    const float eps = 1e-5f;
    glm::vec2 p2(p.x, p.z);
    glm::vec2 a2(a.x, a.z);
    glm::vec2 b2(b.x, b.z);
    glm::vec2 c2(c.x, c.z);
    glm::vec2 v0 = c2 - a2;
    glm::vec2 v1 = b2 - a2;
    glm::vec2 v2 = p2 - a2;
    float d00 = glm::dot(v0, v0);
    float d01 = glm::dot(v0, v1);
    float d11 = glm::dot(v1, v1);
    float d20 = glm::dot(v2, v0);
    float d21 = glm::dot(v2, v1);
    float denom = d00 * d11 - d01 * d01;
    if (std::fabs(denom) < 1e-8f) return false;
    float v = (d11 * d20 - d01 * d21) / denom;
    float w = (d00 * d21 - d01 * d20) / denom;
    float u = 1.0f - v - w;
    return (u >= -eps && v >= -eps && w >= -eps);
}

// Função auxiliar para verificar se um ponto está dentro de uma AABB no plano XZ, com uma expansão opcional.
static bool pointInsideAabbXZ(const glm::vec3& p, const MeshBounds& b, float expand) {
    return p.x >= b.min.x - expand && p.x <= b.max.x + expand
        && p.z >= b.min.z - expand && p.z <= b.max.z + expand;
}

// Estrutura de dados para representar um plano do frustum, com normal e distância.
struct FrustumPlane {
    glm::vec3 n;
    float d;
};

// Função auxiliar para normalizar um plano do frustum, ajustando a normal e a distância.
static void normalizePlane(FrustumPlane& p) {
    float len = glm::length(p.n);
    if (len > 1e-8f) {
        p.n /= len;
        p.d /= len;
    }
}

// Função auxiliar para extrair os planos do frustum a partir de uma matriz de visualização-projeção (VP), 
//armazenando-os em um array de FrustumPlane.
static void extractFrustumPlanes(const glm::mat4& vp, FrustumPlane out[6]) {
    // Planos no formato ax + by + cz + d = 0, extraidos de VP (colunas do glm).
    out[0] = { glm::vec3(vp[0][3] + vp[0][0], vp[1][3] + vp[1][0], vp[2][3] + vp[2][0]), vp[3][3] + vp[3][0] }; // left
    out[1] = { glm::vec3(vp[0][3] - vp[0][0], vp[1][3] - vp[1][0], vp[2][3] - vp[2][0]), vp[3][3] - vp[3][0] }; // right
    out[2] = { glm::vec3(vp[0][3] + vp[0][1], vp[1][3] + vp[1][1], vp[2][3] + vp[2][1]), vp[3][3] + vp[3][1] }; // bottom
    out[3] = { glm::vec3(vp[0][3] - vp[0][1], vp[1][3] - vp[1][1], vp[2][3] - vp[2][1]), vp[3][3] - vp[3][1] }; // top
    out[4] = { glm::vec3(vp[0][3] + vp[0][2], vp[1][3] + vp[1][2], vp[2][3] + vp[2][2]), vp[3][3] + vp[3][2] }; // near
    out[5] = { glm::vec3(vp[0][3] - vp[0][2], vp[1][3] - vp[1][2], vp[2][3] - vp[2][2]), vp[3][3] - vp[3][2] }; // far
    for (int i = 0; i < 6; ++i) normalizePlane(out[i]);
}

// Função auxiliar para verificar se uma AABB está dentro do frustum definido pelos planos,
// retornando true se estiver dentro ou parcialmente dentro, e false se estiver completamente fora.
static bool aabbInFrustum(const MeshBounds& b, const FrustumPlane planes[6]) {
    if (!b.valid) return true;
    for (int i = 0; i < 6; ++i) {
        const FrustumPlane& p = planes[i];
        glm::vec3 v(
            (p.n.x >= 0.0f) ? b.max.x : b.min.x,
            (p.n.y >= 0.0f) ? b.max.y : b.min.y,
            (p.n.z >= 0.0f) ? b.max.z : b.min.z
        );
        if (glm::dot(p.n, v) + p.d < 0.0f) return false;
    }
    return true;
}

// Função auxiliar para transformar os limites de uma malha (MeshBounds) por uma matriz de transformação (glm::mat4),
// retornando os novos limites transformados.
static MeshBounds transformBounds(const MeshBounds& b, const glm::mat4& m) {
    MeshBounds out;
    if (!b.valid) return out;
    glm::vec3 corners[8] = {
        {b.min.x, b.min.y, b.min.z},
        {b.max.x, b.min.y, b.min.z},
        {b.min.x, b.max.y, b.min.z},
        {b.max.x, b.max.y, b.min.z},
        {b.min.x, b.min.y, b.max.z},
        {b.max.x, b.min.y, b.max.z},
        {b.min.x, b.max.y, b.max.z},
        {b.max.x, b.max.y, b.max.z}
    }; // Cantos da AABB original
    glm::vec3 mn( std::numeric_limits<float>::max());
    glm::vec3 mx(-std::numeric_limits<float>::max());
    for (const auto& c : corners) {
        glm::vec3 w = glm::vec3(m * glm::vec4(c, 1.0f));
        mn = glm::min(mn, w);
        mx = glm::max(mx, w);
    } // Cantos transformados
    out.min = mn;
    out.max = mx;
    out.valid = true;
    return out;
}

// Função auxiliar para unir dois MeshBounds, expandindo o destino para incluir a origem.
static void unionBounds(MeshBounds& dst, const MeshBounds& src) {
    if (!src.valid) return;
    if (!dst.valid) {
        dst = src;
        return;
    }
    dst.min = glm::min(dst.min, src.min);
    dst.max = glm::max(dst.max, src.max);
    dst.valid = true;
}

// Funções auxiliares para construir a grelha de colisão, coletar candidatos de colisão,
// calcular chaves de células e índices de células, amostrar células de caminho,
// encontrar a célula caminhável mais próxima e consultar o piso em um ponto da cena. 
static std::int64_t collisionCellKey(int cellX, int cellZ) {
    return (static_cast<std::int64_t>(static_cast<std::uint32_t>(cellX)) << 32) | static_cast<std::uint32_t>(cellZ);
}

// Função auxiliar para calcular o índice da célula de colisão com base em um valor, origem e tamanho da célula.
static int collisionCellIndex(float value, float origin, float cellSize) {
    return static_cast<int>(std::floor((value - origin) / cellSize));
}

// Função auxiliar para construir a grelha de colisão a partir de uma cena carregada (LoadedObjScene),
static void buildCollisionGrid(const LoadedObjScene& buildingScene) {
    gCollisionTris.clear();
    gCollisionTriMarks.clear();
    gCollisionGrid.cells.clear();
    gCollisionGrid.cellSize = 0.75f;

    // Determinar os limites da cena para definir a origem da grelha de colisão.
    glm::vec2 minXZ(std::numeric_limits<float>::max());
    glm::vec2 maxXZ(-std::numeric_limits<float>::max());

    // Iterar sobre todos os objetos na cena e extrair triângulos de colisão a partir dos modelos carregados.
    for (const auto& kv : buildingScene.objects) {
        const LoadedObjModel& obj = kv.second;
        const Model& model = obj.model;
        if (model.indices.size() < 3) continue;

        // Iterar sobre os triângulos do modelo e calcular informações de colisão, incluindo normal, plano, limites e se é caminhável.
        for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
            unsigned int ia = model.indices[i];
            unsigned int ib = model.indices[i + 1];
            unsigned int ic = model.indices[i + 2];
            if (ia >= model.vertices.size() || ib >= model.vertices.size() || ic >= model.vertices.size()) continue;

            // Calcular o triângulo de colisão e suas propriedades.
            CollisionTri tri;
            tri.a = model.vertices[ia].pos;
            tri.b = model.vertices[ib].pos;
            tri.c = model.vertices[ic].pos;
            glm::vec3 normal = glm::cross(tri.b - tri.a, tri.c - tri.a);
            float len2 = glm::dot(normal, normal);
            if (len2 < 1e-18f) continue;
            if (normal.y < 0.0f) normal = -normal;
            tri.normal = normal / std::sqrt(len2);
            tri.planeD = -glm::dot(tri.normal, tri.a);
            tri.walkable = tri.normal.y > 0.05f;
            tri.minXZ = glm::vec2(
                std::min(tri.a.x, std::min(tri.b.x, tri.c.x)),
                std::min(tri.a.z, std::min(tri.b.z, tri.c.z))
            );
            tri.maxXZ = glm::vec2(
                std::max(tri.a.x, std::max(tri.b.x, tri.c.x)),
                std::max(tri.a.z, std::max(tri.b.z, tri.c.z))
            );

            // Atualizar os limites globais da cena com base nos triângulos caminháveis.
            if (tri.walkable) {
                minXZ = glm::min(minXZ, tri.minXZ);
                maxXZ = glm::max(maxXZ, tri.maxXZ);
            }

            // Adicionar o triângulo à lista global de triângulos de colisão.
            gCollisionTris.push_back(tri);
        }
    }

    // Inicializar os marcadores de triângulos de colisão e construir a grelha de colisão, associando triângulos às células correspondentes.
    gCollisionTriMarks.assign(gCollisionTris.size(), 0u);
    if (gCollisionTris.empty()) {
        return;
    }

    // Definir a origem da grelha de colisão com base nos limites mínimos da cena, ajustando para o tamanho da célula.
    gCollisionGrid.origin = minXZ - glm::vec2(gCollisionGrid.cellSize * 0.5f);
    for (std::size_t i = 0; i < gCollisionTris.size(); ++i) {
        const CollisionTri& tri = gCollisionTris[i];
        if (!tri.walkable) continue;

        // Calcular os índices das células de colisão que o triângulo ocupa e associar o triângulo a essas células na grelha.
        int minCellX = collisionCellIndex(tri.minXZ.x, gCollisionGrid.origin.x, gCollisionGrid.cellSize);
        int maxCellX = collisionCellIndex(tri.maxXZ.x, gCollisionGrid.origin.x, gCollisionGrid.cellSize);
        int minCellZ = collisionCellIndex(tri.minXZ.y, gCollisionGrid.origin.y, gCollisionGrid.cellSize);
        int maxCellZ = collisionCellIndex(tri.maxXZ.y, gCollisionGrid.origin.y, gCollisionGrid.cellSize);

        // Iterar sobre as células de colisão que o triângulo ocupa e adicionar o índice do triângulo à lista de triângulos da célula correspondente.
        for (int cellX = minCellX; cellX <= maxCellX; ++cellX) {
            for (int cellZ = minCellZ; cellZ <= maxCellZ; ++cellZ) {
                gCollisionGrid.cells[collisionCellKey(cellX, cellZ)].push_back(i);
            }
        }
    }
}

// Função auxiliar para coletar candidatos de colisão próximos a um ponto de pesquisa (probe) dentro de um raio de busca (searchRadius),
// retornando os índices dos triângulos de colisão encontrados no vetor de saída (out).
static void collectCollisionCandidates(const glm::vec3& probe, float searchRadius, std::vector<std::size_t>& out) {
    out.clear();
    if (gCollisionTris.empty()) return;

    if (gCollisionQueryStamp == 0u) {
        std::fill(gCollisionTriMarks.begin(), gCollisionTriMarks.end(), 0u);
        gCollisionQueryStamp = 1u;
    }
    // Incrementar o carimbo de consulta global para marcar os triângulos processados nesta chamada.
    std::uint32_t stamp = gCollisionQueryStamp++;

    // Calcular os índices das células de colisão que abrangem a área de pesquisa em torno do ponto de pesquisa (probe).
    int minCellX = collisionCellIndex(probe.x - searchRadius, gCollisionGrid.origin.x, gCollisionGrid.cellSize);
    int maxCellX = collisionCellIndex(probe.x + searchRadius, gCollisionGrid.origin.x, gCollisionGrid.cellSize);
    int minCellZ = collisionCellIndex(probe.z - searchRadius, gCollisionGrid.origin.y, gCollisionGrid.cellSize);
    int maxCellZ = collisionCellIndex(probe.z + searchRadius, gCollisionGrid.origin.y, gCollisionGrid.cellSize);

    // Iterar sobre as células de colisão dentro da área de pesquisa e coletar os índices dos triângulos de colisão encontrados.
    for (int cellX = minCellX; cellX <= maxCellX; ++cellX) {
        for (int cellZ = minCellZ; cellZ <= maxCellZ; ++cellZ) {
            auto it = gCollisionGrid.cells.find(collisionCellKey(cellX, cellZ));
            if (it == gCollisionGrid.cells.end()) continue;
            for (std::size_t triIndex : it->second) {
                if (gCollisionTriMarks[triIndex] == stamp) continue;
                gCollisionTriMarks[triIndex] = stamp;
                out.push_back(triIndex);
            }
        }
    }
}

// Funções auxiliares para pathfinding, incluindo cálculo de chaves de células, centros de células, pontos do mundo, consulta de piso e amostragem de células.
static std::int64_t pathCellKey(int cellX, int cellZ) {
    return collisionCellKey(cellX, cellZ);
}

// Função auxiliar para calcular o centro de uma célula de caminho (path cell) com base no contexto de pesquisa (ctx) e nas coordenadas da célula (cellX, cellZ).
static glm::vec2 pathCellCenter(const PathSearchContext& ctx, int cellX, int cellZ) {
    return ctx.origin + glm::vec2((cellX + 0.5f) * ctx.cellSize, (cellZ + 0.5f) * ctx.cellSize);
}

// Função auxiliar para calcular o ponto do mundo correspondente ao centro de uma célula de caminho (path cell) com base no contexto de pesquisa (ctx), 
//nas coordenadas da célula (cellX, cellZ) e na altura do piso (floorY).
static glm::vec3 pathCellWorldPoint(const PathSearchContext& ctx, int cellX, int cellZ, float floorY) {
    glm::vec2 center = pathCellCenter(ctx, cellX, cellZ);
    return glm::vec3(center.x, floorY + 0.03f, center.y);
}

// Função auxiliar para consultar o piso em um ponto da cena (xz) com uma altura preferida (preferredY) dentro do contexto de pesquisa (ctx),
// retornando true se um piso válido for encontrado e armazenando a altura do piso em outY.
static bool queryFloorAtScenePoint(const glm::vec2& xz,
                                   float preferredY,
                                   const PathSearchContext& ctx,
                                   float& outY) {
    glm::vec3 probe(xz.x, preferredY, xz.y);
    std::vector<std::size_t> candidateTris;
    candidateTris.reserve(64);
    collectCollisionCandidates(probe, ctx.searchRadius, candidateTris);

    // Procurar o triângulo caminhável mais próximo do ponto de pesquisa (probe) e calcular a altura do piso correspondente.
    float bestDelta = std::numeric_limits<float>::max();
    float bestY = -1e9f;
    for (std::size_t triIndex : candidateTris) {
        const CollisionTri& tri = gCollisionTris[triIndex];
        if (!tri.walkable) continue;
        if (probe.x < tri.minXZ.x - ctx.searchRadius || probe.x > tri.maxXZ.x + ctx.searchRadius) continue;
        if (probe.z < tri.minXZ.y - ctx.searchRadius || probe.z > tri.maxXZ.y + ctx.searchRadius) continue;
        if (!pointInTriangleXZ(probe, tri.a, tri.b, tri.c)) continue;
        if (std::fabs(tri.normal.y) < 1e-6f) continue;

        // Calcular a altura do piso (y) no ponto de pesquisa (probe) usando a equação do plano do triângulo.
        float y = -(tri.normal.x * probe.x + tri.normal.z * probe.z + tri.planeD) / tri.normal.y;
        if (y < ctx.minAllowedY || y > ctx.maxAllowedY) continue;

        // Calcular a diferença entre a altura do piso encontrada (y) e a altura preferida (preferredY).
        float delta = std::fabs(y - preferredY);
        if (delta < bestDelta || (std::fabs(delta - bestDelta) <= 1e-4f && y > bestY)) {
            bestDelta = delta;
            bestY = y;
        }
    }

    // Se não foi encontrado nenhum triângulo caminhável próximo, retornar false.
    if (bestY <= -1e8f) {
        return false;
    }

    // Se foi encontrado um triângulo caminhável próximo, armazenar a altura do piso encontrada em outY e retornar true.
    outY = bestY;
    return true;
}

// Função auxiliar para amostrar uma célula de caminho (path cell) com base no contexto de pesquisa (ctx), nas coordenadas da célula (cellX, cellZ) e na altura preferida (preferred),
// retornando true se a célula for caminhável e preenchendo a estrutura PathCell (outCell) com informações sobre a célula.
static bool samplePathCell(const PathSearchContext& ctx, int cellX, int cellZ, float preferredY, PathCell& outCell) {
    glm::vec2 center = pathCellCenter(ctx, cellX, cellZ);
    float floorY = 0.0f;
    if (!queryFloorAtScenePoint(center, preferredY, ctx, floorY)) {
        return false;
    }

    // Verificar se a altura do piso encontrada está dentro dos limites permitidos.
    outCell.walkable = true;
    outCell.floorY = floorY;
    return true;
}

// Função auxiliar para encontrar a célula caminhável mais próxima de um ponto preferido (preferredPoint) com uma altura preferida (preferredY),
// dentro do contexto de pesquisa (ctx), retornando true se uma célula caminhável for encontrada e preenchendo as coordenadas da célula (outCellX, outCellZ) e a altura do piso (outFloorY).
static bool findNearestWalkableCell(const PathSearchContext& ctx,
                                    const glm::vec3& preferredPoint,
                                    float preferredY,
                                    int& outCellX,
                                    int& outCellZ,
                                    float& outFloorY) {
    int baseCellX = collisionCellIndex(preferredPoint.x, ctx.origin.x, ctx.cellSize);
    int baseCellZ = collisionCellIndex(preferredPoint.z, ctx.origin.y, ctx.cellSize);

    // Procurar células caminháveis em uma espiral ao redor da célula base, expandindo o raio de busca até um limite máximo.
    const int maxRadius = 10;
    for (int radius = 0; radius <= maxRadius; ++radius) {
        for (int dx = -radius; dx <= radius; ++dx) {
            for (int dz = -radius; dz <= radius; ++dz) {
                if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                int cellX = baseCellX + dx;
                int cellZ = baseCellZ + dz;
                PathCell cell;
                if (!samplePathCell(ctx, cellX, cellZ, preferredY, cell)) continue;
                outCellX = cellX;
                outCellZ = cellZ;
                outFloorY = cell.floorY;
                return true;
            }
        }
    }

    return false;
}

// Função auxiliar para verificar se um segmento de linha entre dois pontos (a e b) é caminhável dentro do contexto de pesquisa (ctx), retornando true se o segmento for caminhável e false caso contrário.
static bool segmentWalkable(const PathSearchContext& ctx, const glm::vec3& a, const glm::vec3& b) {
    glm::vec2 delta(b.x - a.x, b.z - a.z);
    float distance = glm::length(delta);
    int steps = std::max(2, (int)std::ceil(distance / std::max(0.2f, ctx.cellSize * 0.35f)));
    float minY = std::min(a.y, b.y) - ctx.stepHeight;
    float maxY = std::max(a.y, b.y) + ctx.stepHeight;
    float preferredY = (a.y + b.y) * 0.5f;

    // Amostrar pontos ao longo do segmento de linha e verificar se cada ponto está sobre um piso caminhável dentro dos limites de altura permitidos.
    for (int i = 1; i < steps; ++i) {
        float t = (float)i / (float)steps;
        glm::vec2 xz = glm::vec2(a.x, a.z) + glm::vec2(b.x - a.x, b.z - a.z) * t;
        float floorY = 0.0f;
        if (!queryFloorAtScenePoint(xz, preferredY, ctx, floorY)) {
            return false;
        }
        if (floorY < minY || floorY > maxY) {
            return false;
        }
    }

    return true;
}

// Função principal para construir um caminho entre um ponto inicial (startPoint) e um ponto alvo (targetPoint) dentro dos limites de uma malha (buildingBounds), 
//retornando true se um caminho válido for encontrado e preenchendo o vetor de saída (outPath) com os pontos do caminho.
static bool buildPathToTarget(const MeshBounds& buildingBounds,
                              const glm::vec3& startPoint,
                              const glm::vec3& targetPoint,
                              std::vector<glm::vec3>& outPath) {
    outPath.clear();
    if (!buildingBounds.valid || gCollisionTris.empty()) {
        return false;
    }

    // Configurar o contexto de pesquisa (PathSearchContext) com base nos limites da malha e nas propriedades da grelha de colisão.
    PathSearchContext ctx;
    ctx.cellSize = gCollisionGrid.cellSize > 0.0f ? gCollisionGrid.cellSize : 0.75f;
    ctx.origin = glm::vec2(buildingBounds.min.x, buildingBounds.min.z) - glm::vec2(ctx.cellSize * 0.5f);
    ctx.minXZ = glm::vec2(buildingBounds.min.x, buildingBounds.min.z);
    ctx.maxXZ = glm::vec2(buildingBounds.max.x, buildingBounds.max.z);
    ctx.minAllowedY = buildingBounds.min.y - 1.0f;
    ctx.maxAllowedY = buildingBounds.max.y + 1.0f;
    ctx.searchRadius = std::max(0.90f, ctx.cellSize * 3.0f);
    ctx.stepHeight = 0.45f;

    // Encontrar as células caminháveis mais próximas dos pontos inicial e alvo, e armazenar suas coordenadas e alturas do piso.
    int startCellX = 0;
    int startCellZ = 0;
    int goalCellX = 0;
    int goalCellZ = 0;
    float startFloorY = 0.0f;
    float goalFloorY = 0.0f;

    // Se não for possível encontrar células caminháveis próximas aos pontos inicial ou alvo, retornar false.
    if (!findNearestWalkableCell(ctx, startPoint, startPoint.y, startCellX, startCellZ, startFloorY)) {
        return false;
    }
    // Se não for possível encontrar uma célula caminhável próxima ao ponto alvo, retornar false.
    if (!findNearestWalkableCell(ctx, targetPoint, targetPoint.y, goalCellX, goalCellZ, goalFloorY)) {
        return false;
    }

    // Se as células inicial e alvo forem as mesmas, adicionar os pontos inicial e alvo ao caminho de saída e retornar true.
    if (startCellX == goalCellX && startCellZ == goalCellZ) {
        outPath.push_back(pathCellWorldPoint(ctx, startCellX, startCellZ, startFloorY));
        outPath.push_back(pathCellWorldPoint(ctx, goalCellX, goalCellZ, goalFloorY));
        return true;
    }

    // Inicializar a fila de prioridade (openSet) e o mapa de registros de caminho (records) para o algoritmo A*.
    std::priority_queue<PathOpenNode, std::vector<PathOpenNode>, PathOpenCompare> openSet;
    std::unordered_map<std::int64_t, PathRecord> records;
    records.reserve(2048);

    // Inicializar o registro da célula inicial com custo g = 0 e custo f baseado na distância heurística até o ponto alvo.
    PathRecord& startRecord = records[pathCellKey(startCellX, startCellZ)];
    startRecord.g = 0.0f;
    startRecord.f = glm::length(glm::vec2(targetPoint.x - startPoint.x, targetPoint.z - startPoint.z));
    startRecord.floorY = startFloorY;
    startRecord.opened = true;
    PathOpenNode startNode;
    startNode.cellX = startCellX;
    startNode.cellZ = startCellZ;
    startNode.g = 0.0f;
    startNode.f = startRecord.f;
    openSet.push(startNode);

    // Definir as direções de movimento possíveis (8 direções) para o algoritmo A*.
    const std::array<glm::ivec2, 8> directions = {{
        glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1),
        glm::ivec2(1, 1), glm::ivec2(1, -1), glm::ivec2(-1, 1), glm::ivec2(-1, -1)
    }};

    // Variável para armazenar o registro da célula alvo quando encontrado
    PathRecord* goalRecord = nullptr;

    // Loop principal do algoritmo A* para explorar as células abertas até encontrar o caminho ou esgotar as opções.
    while (!openSet.empty()) {
        PathOpenNode current = openSet.top();
        openSet.pop();

        // Verificar se a célula atual já foi fechada (processada) e continuar para a próxima iteração se for o caso.
        auto currentIt = records.find(pathCellKey(current.cellX, current.cellZ));
        if (currentIt == records.end()) continue;
        PathRecord& currentRecord = currentIt->second;
        if (currentRecord.closed) continue;

        // Marcar a célula atual como fechada (processada) e verificar se é a célula alvo.
        currentRecord.closed = true;
        if (current.cellX == goalCellX && current.cellZ == goalCellZ) {
            goalRecord = &currentRecord;
            break;
        }

        // Calcular o ponto do mundo correspondente à célula atual para verificar a caminhabilidade dos segmentos de linha.
        glm::vec3 currentPoint = pathCellWorldPoint(ctx, current.cellX, current.cellZ, currentRecord.floorY);

        // Explorar as células vizinhas nas 8 direções possíveis e calcular os custos g e f para cada célula vizinha.
        for (const glm::ivec2& dir : directions) {
            int nextCellX = current.cellX + dir.x;
            int nextCellZ = current.cellZ + dir.y;
            PathCell nextCell;
            if (!samplePathCell(ctx, nextCellX, nextCellZ, currentRecord.floorY, nextCell)) continue;
            if (std::fabs(nextCell.floorY - currentRecord.floorY) > ctx.stepHeight) continue;

            // Verificar se a movimentação diagonal é possível, garantindo que não haja obstáculos nas células adjacentes.
            if (dir.x != 0 && dir.y != 0) {
                PathCell sideA;
                PathCell sideB;
                if (!samplePathCell(ctx, current.cellX + dir.x, current.cellZ, currentRecord.floorY, sideA)) continue;
                if (!samplePathCell(ctx, current.cellX, current.cellZ + dir.y, currentRecord.floorY, sideB)) continue;
            }

            // Calcular o ponto do mundo correspondente à célula vizinha para verificar a caminhabilidade do segmento de linha.
            glm::vec3 nextPoint = pathCellWorldPoint(ctx, nextCellX, nextCellZ, nextCell.floorY);
            if (!segmentWalkable(ctx, currentPoint, nextPoint)) continue;

            // Calcular o custo g tentativo para a célula vizinha, considerando a distância e a diferença de altura.
            float tentativeG = currentRecord.g
                + glm::length(glm::vec2(nextPoint.x - currentPoint.x, nextPoint.z - currentPoint.z))
                + std::fabs(nextCell.floorY - currentRecord.floorY) * 0.25f;

            // Verificar se a célula vizinha já foi aberta e se o custo g tentativo é maior ou igual ao custo g existente, continuando para a próxima célula vizinha se for o caso.
            std::int64_t nextKey = pathCellKey(nextCellX, nextCellZ);
            PathRecord& nextRecord = records[nextKey];
            if (nextRecord.opened && tentativeG >= nextRecord.g) continue;

            // Atualizar o registro da célula vizinha com os novos custos g e f, a altura do piso, as coordenadas do pai e marcar como aberta.
            nextRecord.g = tentativeG;
            nextRecord.floorY = nextCell.floorY;
            nextRecord.parentX = current.cellX;
            nextRecord.parentZ = current.cellZ;
            nextRecord.closed = false;
            nextRecord.opened = true;
            glm::vec2 heuristicXZ(targetPoint.x - nextPoint.x, targetPoint.z - nextPoint.z);
            float heightPenalty = std::fabs(goalFloorY - nextCell.floorY) * 0.15f;
            nextRecord.f = tentativeG + glm::length(heuristicXZ) + heightPenalty;
            PathOpenNode nextNode;
            nextNode.cellX = nextCellX;
            nextNode.cellZ = nextCellZ;
            nextNode.g = nextRecord.g;
            nextNode.f = nextRecord.f;
            openSet.push(nextNode);
        }
    }

    // Se não foi encontrado um caminho até a célula alvo, retornar false.
    if (goalRecord == nullptr) {
        return false;
    }

    // Reconstruir o caminho a partir da célula alvo até a célula inicial, armazenando os pontos do caminho em rawPath.
    std::vector<glm::vec3> rawPath;
    rawPath.push_back(glm::vec3(startPoint.x, startFloorY + 0.03f, startPoint.z));

    // Reconstruir o caminho a partir da célula alvo até a célula inicial, armazenando os pontos do caminho em pathCells.
    std::vector<glm::vec3> pathCells;
    int walkCellX = goalCellX;
    int walkCellZ = goalCellZ;
    while (!(walkCellX == startCellX && walkCellZ == startCellZ)) {
        auto it = records.find(pathCellKey(walkCellX, walkCellZ));
        if (it == records.end()) break;
        const PathRecord& record = it->second;
        pathCells.push_back(pathCellWorldPoint(ctx, walkCellX, walkCellZ, record.floorY));
        if (record.parentX == walkCellX && record.parentZ == walkCellZ) break;
        walkCellX = record.parentX;
        walkCellZ = record.parentZ;
    }
    // Inverter a ordem dos pontos do caminho para que vá do ponto inicial ao ponto alvo.
    std::reverse(pathCells.begin(), pathCells.end());
    rawPath.insert(rawPath.end(), pathCells.begin(), pathCells.end());
    rawPath.push_back(glm::vec3(targetPoint.x, goalFloorY + 0.03f, targetPoint.z));

    // Simplificar o caminho removendo pontos intermediários desnecessários, mantendo apenas os pontos essenciais para a caminhada.
    std::vector<glm::vec3> simplified;
    simplified.reserve(rawPath.size());
    simplified.push_back(rawPath.front());
    std::size_t anchorIndex = 0;
    while (anchorIndex + 1 < rawPath.size()) {
        std::size_t bestIndex = anchorIndex + 1;
        for (std::size_t candidateIndex = anchorIndex + 2; candidateIndex < rawPath.size(); ++candidateIndex) {
            if (segmentWalkable(ctx, rawPath[anchorIndex], rawPath[candidateIndex])) {
                bestIndex = candidateIndex;
            } else {
                break;
            }
        }
        simplified.push_back(rawPath[bestIndex]);
        anchorIndex = bestIndex;
    }

    // Mover o caminho simplificado para o vetor de saída (outPath) e retornar true se houver pelo menos dois pontos no caminho.
    outPath = std::move(simplified);
    return outPath.size() >= 2;
}

// Função auxiliar para processar a entrada do usuário, incluindo teclas de controle para alternar modos, rotacionar o modelo e ajustar a altura da câmera.
static void processInput(GLFWwindow* window) {
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    // Alternar entre o modo de primeira pessoa e o modo de visualização normal ao pressionar a tecla P.
    static bool pWasDown = false;
    bool pDown = glfwGetKey(window, GLFW_KEY_P) == GLFW_PRESS;
    if (pDown && !pWasDown) {
        gFirstPersonMode = !gFirstPersonMode;
        firstMouse = true;
    }
    pWasDown = pDown;

    // Se a lista de UI estiver aberta, não processar outras entradas de controle.
    if (gUiListOpen) {
        return;
    }

    // Rotação do modelo (não mexe na câmara):
    // - r: roda para a direita
    // - e: roda para a esquerda
    const float rotSpeed = 1.6f; // rad/s
    if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS)
        gModelYawRad += rotSpeed * deltaTime;
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
        gModelYawRad -= rotSpeed * deltaTime;

    // Z desce a câmara e X sobe a câmara em relação ao humano.
    const float camVerticalSpeed = 1.8f;
    if (glfwGetKey(window, GLFW_KEY_Z) == GLFW_PRESS)
        gCameraHeightOffset -= camVerticalSpeed * deltaTime;
    if (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS)
        gCameraHeightOffset += camVerticalSpeed * deltaTime;

    gCameraHeightOffset = std::max(-4.0f, std::min(4.0f, gCameraHeightOffset));
}

// Função auxiliar para verificar se um ponto (x, y) está dentro de um retângulo definido por (rx, ry, rw, rh).
static bool pointInRect(float x, float y, float rx, float ry, float rw, float rh) {
    return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

int main() {
    // Inicialização de GLFW + criação de contexto OpenGL.
    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit()) {
        std::cerr << "Falha ao inicializar GLFW" << std::endl;
        return -1;
    }

    // Configurar a versão do OpenGL e o perfil do contexto.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    // Criar a janela GLFW com as dimensões especificadas e o título "OBJ/MTL Viewer".
    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "OBJ/MTL Viewer", nullptr, nullptr);
    if (!window) {
        std::cerr << "Falha ao criar janela" << std::endl;
        std::cerr << "Dica: se estiveres em WSL, confirma que tens WSLg ativo ou um servidor X e que $DISPLAY/$WAYLAND_DISPLAY estão configurados." << std::endl;
        glfwTerminate();
        return -1;
    }

    // Tornar o contexto OpenGL da janela atual e configurar os callbacks de redimensionamento, movimento do cursor, rolagem, entrada do cursor e foco da janela.
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetScrollCallback(window, scroll_callback);
    glfwSetCursorEnterCallback(window, cursor_enter_callback);
    glfwSetWindowFocusCallback(window, window_focus_callback);
    // Mouse-look sem capturar o cursor (mais robusto em WSL/X11/Wayland).
    // Se quiseres estilo FPS (cursor capturado), podemos voltar a GLFW_CURSOR_DISABLED.
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    // Garantir estado inicial consistente do rato.
    firstMouse = true;
    glfwSwapInterval(1);

    // Inicializar GLEW para carregar as funções OpenGL.
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        std::cerr << "Falha ao inicializar GLEW" << std::endl;
        glfwTerminate();
        return -1;
    }

    // Habilitar teste de profundidade para renderização 3D correta.
    glEnable(GL_DEPTH_TEST);

    // Inicializar a tela de autenticação (login) antes de prosseguir para a renderização principal.
    if (!runAuthScreen(window)) {
        glfwTerminate();
        return 0;
    }

    // Inicializar os shaders para renderização da interface do usuário (UI) e do caminho (pathfinding).
    renderer::Shader uiShader("shaders/ui_2d.vs", "shaders/ui_2d.fs");
    renderer::Shader pathShader("shaders/path_3d.vs", "shaders/path_3d.fs");

    // Criar e configurar os buffers de vértices (VBO), arrays de vértices (VAO) e buffers de elementos (EBO) para a renderização da UI e do caminho.
    GLuint uiVao = 0;
    GLuint uiVbo = 0;
    GLuint uiEbo = 0;
    glGenVertexArrays(1, &uiVao);
    glGenBuffers(1, &uiVbo);
    glGenBuffers(1, &uiEbo);
    glBindVertexArray(uiVao);
    glBindBuffer(GL_ARRAY_BUFFER, uiVbo);
    glBufferData(GL_ARRAY_BUFFER, 2 * sizeof(float) * 4096, nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, uiEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(unsigned int) * 4096, nullptr, GL_DYNAMIC_DRAW);

    // Criar e configurar os buffers de vértices (VBO) e arrays de vértices (VAO) para a renderização do caminho (pathfinding).
    GLuint pathVao = 0;
    GLuint pathVbo = 0;
    glGenVertexArrays(1, &pathVao);
    glGenBuffers(1, &pathVbo);
    glBindVertexArray(pathVao);
    glBindBuffer(GL_ARRAY_BUFFER, pathVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(glm::vec3) * 4096, nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    // Imprimir o diretório de trabalho atual para depuração.
    std::cout << "[viewer] CWD: " << getCurrentWorkingDir() << std::endl;

    // Shader Phong simples
    const std::string vsPath = "shaders/basic_phong.vs";
    const std::string fsPath = "shaders/basic_phong.fs";
    if (!fileExists(vsPath) || !fileExists(fsPath)) {
        std::cerr << "[viewer] Não encontrei os shaders em paths relativos." << std::endl;
        std::cerr << "         Esperado: " << vsPath << " e " << fsPath << std::endl;
        std::cerr << "         Executa o programa a partir da raiz do projeto (onde existe a pasta 'shaders')." << std::endl;
    }
    renderer::Shader shader(vsPath.c_str(), fsPath.c_str());

    // Carregar o novo OBJ definitivo do edifício e o OBJ do humano separadamente.
    // O polo 6 substitui o teste sem alterar a lógica de posicionamento da cena.
    const std::string sceneObjPath = "ficheiros obj e mtl/polo 6.obj";
    if (!fileExists(sceneObjPath)) {
        std::cerr << "[viewer] OBJ da cena não encontrado: " << sceneObjPath << std::endl;
    } // Nota: o polo 6.obj deve ter um objeto chamado "Polo_6" para que a bounding box seja calculada corretamente.
    LoadedObjScene buildingScene = loadObjSceneWithMtl(sceneObjPath);

    // Carregar o humano finalizado, que deve ter uma bounding box razoável para cálculo de altura e posição do olho.
    const std::string humanObjPath = "ficheiros obj e mtl/Humano_Final.obj";
    if (!fileExists(humanObjPath)) {
        std::cerr << "[viewer] OBJ do humano não encontrado: " << humanObjPath << std::endl;
    }
    LoadedObjScene humanScene = loadObjSceneWithMtl(humanObjPath);

    // Imprimir os nomes dos objetos carregados para depuração.
    if (!buildingScene.objects.empty()) {
        std::cout << "[viewer] Objetos no polo 6.obj:";
        for (const auto& kv : buildingScene.objects) {
            std::cout << " " << kv.first;
        }
        std::cout << std::endl;
    }
    // Imprimir os nomes dos objetos carregados no humano para depuração.
    if (!humanScene.objects.empty()) {
        std::cout << "[viewer] Objetos no Humano_Final.obj:";
        for (const auto& kv : humanScene.objects) {
            std::cout << " " << kv.first;
        }
        std::cout << std::endl;
    }

    // Calcular a bounding box do edifício procurando o objeto "Polo_6" no arquivo OBJ carregado.
    MeshBounds buildingBounds{};

    // Procurar o objeto "Polo_6" no arquivo OBJ carregado e calcular a bounding box do edifício.
    for (auto& kv : buildingScene.objects) {
        std::string base = baseObjectName(kv.first);
        std::string baseLower = toLowerCopy(base);
        if (baseLower == "polo_6") {
            unionBounds(buildingBounds, kv.second.bounds);
        }
    }

    // Se a bounding box do edifício não for válida, imprimir uma mensagem de erro.
    if (!buildingBounds.valid) {
        std::cerr << "Edifício carregado sem geometria. Verifica nome do objeto Polo_6." << std::endl;
    }
    MeshBounds humanBounds{};
    for (auto& kv : humanScene.objects) {
        unionBounds(humanBounds, kv.second.bounds);
    }

    // Se a bounding box do humano for válida, calcular a posição base local, altura e altura do olho do humano, e marcar a geometria do humano como pronta.
    if (humanBounds.valid) {
        gHumanBaseLocalCache = glm::vec3((humanBounds.min.x + humanBounds.max.x) * 0.5f,
                                         humanBounds.min.y,
                                         (humanBounds.min.z + humanBounds.max.z) * 0.5f);
        gHumanHeightCache = std::max(0.00001f, humanBounds.max.y - humanBounds.min.y);
        gHumanEyeHeightCache = gHumanHeightCache * 0.85f;
        gHumanGeometryCacheReady = true;
    }

    // Se a bounding box do humano não for válida, imprimir uma mensagem de erro.
    if (!humanBounds.valid) {
        std::cerr << "Humano carregado sem geometria. Verifica o ficheiro Humano_Final.obj." << std::endl;
    }

    // Construir a grelha de colisão para o edifício se ainda não tiver sido inicializada.
    if (!gCollisionInit) {
        buildCollisionGrid(buildingScene);
        gCollisionInit = true;
    }
    // Normalizar o edifício: centrar e escalar para caber bem na câmara.
    glm::mat4 buildingMat(1.0f);
    glm::vec3 buildingCenter(0.0f);
    glm::vec3 buildingSize(1.0f);
    float buildingScale = 1.0f;
    if (buildingBounds.valid) {
        buildingCenter = 0.5f * (buildingBounds.min + buildingBounds.max);
        buildingSize = (buildingBounds.max - buildingBounds.min);
        float maxExtent = std::max(buildingSize.x, std::max(buildingSize.y, buildingSize.z));
        const float targetExtent = 8.0f;
        buildingScale = (maxExtent > 0.00001f) ? (targetExtent / maxExtent) : 1.0f;
        buildingMat = glm::scale(glm::mat4(1.0f), glm::vec3(buildingScale));
        buildingMat = glm::translate(buildingMat, -buildingCenter);

    }

    // Nota: o humano deve manter posição/escala originais do ficheiro.

    // Luz tipo "sol" (direcional): direção fixa no mundo.
    // Ajusta estes valores se quiseres o sol mais alto/mais lateral.
    glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.20f, -1.0f, -0.12f));
    glm::vec3 lightColor(1.0f, 1.0f, 1.0f);

    // Variáveis de tempo para cálculo de deltaTime entre frames.
    bool prevUiLeftDown = false;

    // Loop principal de renderização
    while (!glfwWindowShouldClose(window)) {
        if (gUiLogoutRequested) {
            gUiLogoutRequested = false;
            gUiListOpen = false;
            gUiListScroll = 0.0f;
            gActivePathPoints.clear();
            gActivePathTargetName.clear();
            gActivePathValid = false;
            firstMouse = true;
            if (!runAuthScreen(window)) {
                break;
            }
            continue;
        }

        // Calcular o tempo delta entre frames para movimentos suaves e consistentes.
        float currentFrame = (float)glfwGetTime();
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        // Processar a entrada do usuário, incluindo teclas de controle para alternar modos, rotacionar o modelo e ajustar a altura da câmera.
        processInput(window);

        // Limpar o buffer de cor e profundidade para preparar a renderização do próximo frame.
        glClearColor(0.12f, 0.14f, 0.18f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // Projeção usa tamanho real do framebuffer para manter o aspeto correto em resize/HiDPI.
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)gFramebufferWidth / (float)gFramebufferHeight, 0.1f, 50.0f);

        // Transformacao global da cena (edificio + humano)
        glm::mat4 modelRot = glm::rotate(glm::mat4(1.0f), gModelYawRad, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 sceneTransform = modelRot * buildingMat;

        // Calcular a posição da câmara com base na posição do humano e na altura da câmara.
        if (gHumanGeometryCacheReady) {
            if (!gHumanLocalPosInit) {
                gHumanYawDeg = 0.0f;
                gHumanLocalPosInit = true;
            }

            // Movimento do humano (primeira pessoa)
            float moveSpeed = 0.35f;
            if (buildingScale > 1.0f) moveSpeed = moveSpeed / buildingScale;
            const float turnSpeed = 90.0f;
            const float humanRadius = 0.30f;

            // Rotação do humano com as teclas esquerda/direita.
            if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) gHumanYawDeg -= turnSpeed * deltaTime;
            if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) gHumanYawDeg += turnSpeed * deltaTime;

            // Calcular a posição desejada do humano com base na entrada do usuário e na direção para a qual ele está a olhar.
            const glm::vec3& humanBaseLocal = gHumanBaseLocalCache;
            float humanHeight = gHumanHeightCache;
            const float stepLimit = humanHeight * 0.60f;
            const float floorEps = 0.010f;
            const float footRadius = humanRadius * 0.75f;
            const float probeSearchRadius = std::max(0.90f, humanRadius * 3.0f);

            // Calcular a posição anterior do humano e determinar se ele está a mover-se para a frente com base na tecla UP.
            glm::vec3 prevPos = gHumanLocalPos;
            bool movingForward = glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS;

            // Calcular os vetores de direção para frente e para a direita com base no ângulo de rotação do humano.
            float yawRad = glm::radians(gHumanYawDeg + gHumanHeadingOffsetDeg);
            glm::vec3 forwardModel(std::sin(yawRad), 0.0f, -std::cos(yawRad));
            glm::vec3 rightModel(std::cos(yawRad), 0.0f, std::sin(yawRad));
            if (glm::dot(forwardModel, forwardModel) < 1e-8f) forwardModel = glm::vec3(0.0f, 0.0f, -1.0f);
            if (glm::dot(rightModel, rightModel) < 1e-8f) rightModel = glm::vec3(1.0f, 0.0f, 0.0f);

            // Calcular o movimento desejado do humano com base na direção para a qual ele está a olhar e na velocidade de movimento.
            glm::vec3 desiredMove(0.0f);
            if (movingForward) {
                desiredMove = forwardModel * (moveSpeed * deltaTime);
            }

            // Calcular a posição candidata do humano com base na posição anterior e no movimento desejado, mantendo a altura constante.
            glm::vec3 candidate = prevPos + desiredMove;
            candidate.y = prevPos.y;

            // Calcular os limites mínimo e máximo de altura para o humano com base na posição anterior e na altura do humano.
            float baseY = prevPos.y + humanBaseLocal.y;
            float minY = baseY - stepLimit;
            float maxY = baseY + stepLimit;

            // Calcular os pontos de suporte para o humano, incluindo o centro, frente, direita e esquerda, com base na posição candidata e no raio da posição do pé.
            glm::vec3 supportCenter = candidate;
            glm::vec3 supportNearForward = candidate + forwardModel * (footRadius * 1.0f);
            glm::vec3 supportForward = candidate + forwardModel * (footRadius * 2.0f);
            glm::vec3 supportFarForward = candidate + forwardModel * (footRadius * 6.0f);
            glm::vec3 supportRight = candidate + rightModel * footRadius;
            glm::vec3 supportLeft = candidate - rightModel * footRadius;

            // Calcular a altura do piso para cada ponto de suporte, procurando o piso mais próximo dentro dos limites de altura permitidos.
            static std::vector<std::size_t> candidateTris;
            candidateTris.clear();
            candidateTris.reserve(64);

            // Função lambda para encontrar a altura do piso no ponto de suporte, verificando as colisões com os triângulos caminháveis.
            auto findFloorAtProbe = [&](const glm::vec3& probe, float minAllowedY, float maxAllowedY) {
                float bestY = -1e9f;
                glm::vec3 worldProbe = humanBaseLocal + probe;
                collectCollisionCandidates(worldProbe, probeSearchRadius, candidateTris);
                for (std::size_t triIndex : candidateTris) {
                    const CollisionTri& tri = gCollisionTris[triIndex];
                    if (!tri.walkable) continue;
                    if (worldProbe.x < tri.minXZ.x - probeSearchRadius || worldProbe.x > tri.maxXZ.x + probeSearchRadius) continue;
                    if (worldProbe.z < tri.minXZ.y - probeSearchRadius || worldProbe.z > tri.maxXZ.y + probeSearchRadius) continue;
                    if (!pointInTriangleXZ(worldProbe, tri.a, tri.b, tri.c)) continue;
                    float y = -(tri.normal.x * worldProbe.x + tri.normal.z * worldProbe.z + tri.planeD) / tri.normal.y;
                    if (y < minAllowedY || y > maxAllowedY) continue;
                    if (y > bestY) bestY = y;
                }
                return bestY;
            };

            // Função lambda para encontrar a altura do piso no primeiro ponto de suporte válido, verificando os pontos de suporte em ordem.
            auto firstFloorInOrder = [&](const glm::vec3* probes, int count, float minAllowedY, float maxAllowedY) {
                for (int i = 0; i < count; ++i) {
                    float probeFloorY = findFloorAtProbe(probes[i], minAllowedY, maxAllowedY);
                    if (probeFloorY > -1e8f) return probeFloorY;
                }
                return -1e9f;
            };

            // Criar arrays de pontos de suporte para o centro e para frente do humano, a serem verificados em ordem.
            std::array<glm::vec3, 3> centerProbes = { supportCenter, supportRight, supportLeft };
            std::array<glm::vec3, 3> forwardProbes = { supportNearForward, supportForward, supportFarForward };

            // Calcular a altura do piso para o centro e para frente do humano, verificando os pontos de suporte em ordem.
            float centerFloorY = firstFloorInOrder(centerProbes.data(), (int)centerProbes.size(), minY, maxY);
            float forwardFloorY = firstFloorInOrder(forwardProbes.data(), (int)forwardProbes.size(), minY, maxY);

            // Determinar a altura do piso final a ser usada para ajustar a posição do humano, dependendo se ele está a mover-se para a frente ou não.
            float floorY = -1e9f;
            if (movingForward) {
                floorY = forwardFloorY;
                if (floorY <= -1e8f) {
                    floorY = centerFloorY;
                }
            } else {
                floorY = centerFloorY;
                if (floorY <= -1e8f) {
                    floorY = forwardFloorY;
                }
            }

            // Ajustar a posição candidata do humano com base na altura do piso encontrada, garantindo que ele não fique abaixo do piso.
            if (floorY > -1e8f) {
                candidate.y = floorY - humanBaseLocal.y + floorEps;
            } else {
                float currentCenterFloorY = firstFloorInOrder(centerProbes.data(), (int)centerProbes.size(), baseY - stepLimit, baseY + stepLimit);
                float currentForwardFloorY = firstFloorInOrder(forwardProbes.data(), (int)forwardProbes.size(), baseY - stepLimit, baseY + stepLimit);
                float currentFloorY = movingForward && currentForwardFloorY > -1e8f ? currentForwardFloorY : currentCenterFloorY;
                if (currentFloorY <= -1e8f) currentFloorY = currentForwardFloorY;
                if (currentFloorY > -1e8f) {
                    candidate = prevPos;
                    candidate.y = currentFloorY - humanBaseLocal.y + floorEps;
                } else if (movingForward) {
                    candidate = prevPos;
                }
            }

            gHumanLocalPos = candidate;
        }

        // Camera em primeira pessoa ou terceira pessoa, dependendo do modo ativo.
        if (gHumanGeometryCacheReady) {
            const float humanHeight = gHumanHeightCache;
            const float eyeHeight = gHumanEyeHeightCache;
            const glm::vec3& humanBaseLocal = gHumanBaseLocalCache;
            glm::vec3 targetLocal = humanBaseLocal + gHumanLocalPos + glm::vec3(0.0f, eyeHeight, 0.0f);
            glm::vec3 targetWorld = glm::vec3(sceneTransform * glm::vec4(targetLocal, 1.0f));
            float worldHumanHeight = humanHeight * buildingScale;
            float thirdPersonDistance = std::max(0.5f, worldHumanHeight * 1.6f);
            glm::vec3 orbitDir;
            orbitDir.x = std::cos(glm::radians(gOrbitYaw)) * std::cos(glm::radians(gOrbitPitch));
            orbitDir.y = std::sin(glm::radians(gOrbitPitch));
            orbitDir.z = std::sin(glm::radians(gOrbitYaw)) * std::cos(glm::radians(gOrbitPitch));
            if (glm::dot(orbitDir, orbitDir) < 1e-6f) orbitDir = glm::vec3(0.0f, 0.0f, -1.0f);
            orbitDir = glm::normalize(orbitDir);
            if (gFirstPersonMode) {
                glm::vec3 firstPersonPos = targetWorld + glm::vec3(0.0f, gCameraHeightOffset, 0.0f);
                camera.Position = firstPersonPos;
                camera.SetLookAt(firstPersonPos + orbitDir);
            } else {
                camera.Position = targetWorld - orbitDir * thirdPersonDistance + glm::vec3(0.0f, worldHumanHeight * 0.15f + gCameraHeightOffset, 0.0f);
                camera.SetLookAt(targetWorld);
            }
        }

        // Calcular a matriz de visualização da câmara e a matriz de projeção * visualização (VP) para extração dos planos do frustum.
        glm::mat4 view = camera.GetViewMatrix();
        glm::mat4 vp = projection * view;
        FrustumPlane frustum[6];
        extractFrustumPlanes(vp, frustum);

        // Renderizar a cena do edifício e do humano com o shader Phong, aplicando as transformações de modelo, visualização e projeção, bem como as propriedades de iluminação.
        shader.use();
        shader.setMat4("projection", projection);
        shader.setMat4("view", view);
        shader.setMat4("model", sceneTransform);

        // Definir a direção do sol, a posição da câmara e a cor da luz no shader.
        shader.setVec3("sunDirection", sunDirection);
        shader.setVec3("viewPos", camera.Position);
        shader.setVec3("lightColor", lightColor);

        // Renderizar os objetos transparentes do edifício em ordem de distância da câmara para garantir a correta mistura de transparência.
        static std::vector<TransparentDrawItem> transparentBuildingItems;
        transparentBuildingItems.clear();
        transparentBuildingItems.reserve(buildingScene.objects.size());

        // Desenhar o edifício com os respetivos materiais
        for (const auto& kv : buildingScene.objects) {
            const LoadedObjModel& obj = kv.second;
            glm::mat4 objModel = sceneTransform;

            // Calcular a bounding box do objeto no espaço do mundo e verificar se está dentro do frustum da câmara para decidir se deve ser desenhado.
            MeshBounds worldBounds = transformBounds(obj.bounds, objModel);
            if (!aabbInFrustum(worldBounds, frustum)) {
                continue;
            }

            // Verificar a opacidade do material do objeto e, se for transparente, adicionar à lista de itens transparentes para desenhar depois.
            float opacity = std::max(0.0f, std::min(1.0f, obj.material.opacity));
            if (opacity < 0.999f) {
                TransparentDrawItem item;
                item.obj = &obj;
                item.worldBounds = worldBounds;
                glm::vec3 center = 0.5f * (worldBounds.min + worldBounds.max);
                glm::vec3 delta = center - camera.Position;
                item.dist2 = glm::dot(delta, delta);
                transparentBuildingItems.push_back(item);
                continue;
            }

            // Definir as propriedades do material no shader e desenhar o modelo do objeto.
            shader.setMat4("model", objModel);
            shader.setVec3("materialKa", obj.material.Ka);
            shader.setVec3("materialKd", obj.material.Kd);
            shader.setVec3("materialKs", obj.material.Ks);
            shader.setFloat("materialNs", obj.material.Ns);
            shader.setFloat("materialOpacity", 1.0f);
            obj.model.draw();
        }

        // Desenhar o humano com os respetivos materiais, aplicando a transformação de modelo específica para o humano.
        if (gHumanGeometryCacheReady) {
            const glm::vec3& humanBaseLocal = gHumanBaseLocalCache;
            glm::mat4 humanRot = glm::rotate(glm::mat4(1.0f), glm::radians(gHumanYawDeg + gHumanHeadingOffsetDeg), glm::vec3(0.0f, 1.0f, 0.0f));
            glm::mat4 humanModelMat = sceneTransform
                * glm::translate(glm::mat4(1.0f), gHumanLocalPos)
                * glm::translate(glm::mat4(1.0f), humanBaseLocal)
                * humanRot
                * glm::translate(glm::mat4(1.0f), -humanBaseLocal);

            // Renderizar os objetos do humano, verificando se estão dentro do frustum da câmara antes de desenhar.
            for (const auto& kv : humanScene.objects) {
                const LoadedObjModel& obj = kv.second;
                MeshBounds objWorldBounds = transformBounds(obj.bounds, humanModelMat);
                if (!aabbInFrustum(objWorldBounds, frustum)) {
                    continue;
                }

                // Definir as propriedades do material no shader e desenhar o modelo do objeto do humano.
                shader.setMat4("model", humanModelMat);
                shader.setVec3("materialKa", obj.material.Ka);
                shader.setVec3("materialKd", obj.material.Kd);
                shader.setVec3("materialKs", obj.material.Ks);
                shader.setFloat("materialNs", obj.material.Ns);
                shader.setFloat("materialOpacity", 1.0f);
                obj.model.draw();
            }
        }

        // Renderizar os itens transparentes do edifício em ordem de distância da câmara, habilitando a mistura de cores e desabilitando a escrita no buffer de profundidade
        // para garantir a correta mistura de transparência.
        if (!transparentBuildingItems.empty()) {
            std::sort(transparentBuildingItems.begin(), transparentBuildingItems.end(), [](const TransparentDrawItem& a, const TransparentDrawItem& b) {
                return a.dist2 > b.dist2;
            });
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            for (const auto& item : transparentBuildingItems) {
                const LoadedObjModel& obj = *item.obj;
                shader.setMat4("model", sceneTransform);
                shader.setVec3("materialKa", obj.material.Ka);
                shader.setVec3("materialKd", obj.material.Kd);
                shader.setVec3("materialKs", obj.material.Ks);
                shader.setFloat("materialNs", obj.material.Ns);
                shader.setFloat("materialOpacity", std::max(0.0f, std::min(1.0f, obj.material.opacity)));
                obj.model.draw();
            }
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        // Renderizar o caminho ativo, se houver, usando o shader de caminho e desenhando uma linha conectando os pontos do caminho.
        if (gActivePathValid && gActivePathPoints.size() >= 2) {
            pathShader.use();
            pathShader.setMat4("projection", projection);
            pathShader.setMat4("view", view);
            pathShader.setMat4("model", sceneTransform);
            pathShader.setVec3("color", glm::vec3(0.10f, 0.58f, 1.0f));

            // Renderizar a linha do caminho usando o VAO e VBO configurados para os pontos do caminho.
            glBindVertexArray(pathVao);
            glBindBuffer(GL_ARRAY_BUFFER, pathVbo);
            glBufferData(GL_ARRAY_BUFFER, gActivePathPoints.size() * sizeof(glm::vec3), gActivePathPoints.data(), GL_DYNAMIC_DRAW);
            glLineWidth(4.0f);
            glDrawArrays(GL_LINE_STRIP, 0, (GLsizei)gActivePathPoints.size());
            glBindVertexArray(0);
        }

        // Renderizar a interface do usuário (UI) em 2D, desabilitando o teste de profundidade e usando uma projeção ortográfica para desenhar elementos da UI, como botões de logout e lista.
        glDisable(GL_DEPTH_TEST);
        glm::mat4 uiProjection = glm::ortho(0.0f, (float)gFramebufferWidth, (float)gFramebufferHeight, 0.0f, -1.0f, 1.0f);

        // Renderizar o botão de logout no canto inferior esquerdo da tela, desenhando um retângulo e o texto "LOGOUT" dentro dele.
        const float logoutX = 18.0f;
        const float logoutY = (float)gFramebufferHeight - 48.0f;
        const float logoutW = 160.0f;
        const float logoutH = 30.0f;

        // Renderizar o botão de lista no canto superior direito da tela, desenhando um retângulo e o texto "LISTA" ou "FECHAR" dentro dele, dependendo do estado da lista.
        const float listButtonW = 150.0f;
        const float listButtonH = 30.0f;
        const float listButtonX = (float)gFramebufferWidth - listButtonW - 18.0f;
        const float listButtonY = 18.0f;

        // Renderizar o botão de logout e o botão de lista, desenhando retângulos e textos correspondentes.
        drawUiRect(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, logoutX, logoutY, logoutW, logoutH, glm::vec4(0.18f, 0.20f, 0.26f, 0.95f));
        drawUiText(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, "LOGOUT", logoutX + 18.0f, logoutY + 8.0f, 2.8f, glm::vec4(0.96f, 0.96f, 0.98f, 1.0f));

        // Renderizar o botão de lista, desenhando um retângulo e o texto correspondente, dependendo do estado da lista (aberta ou fechada).
        drawUiRect(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, listButtonX, listButtonY, listButtonW, listButtonH, glm::vec4(0.18f, 0.20f, 0.26f, 0.95f));
        drawUiText(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, gUiListOpen ? "FECHAR" : "LISTA", listButtonX + 22.0f, listButtonY + 8.0f, 2.8f, glm::vec4(0.96f, 0.96f, 0.98f, 1.0f));

        // Renderizar a lista de itens da UI, se estiver aberta, desenhando um painel com rolagem e os itens da lista dentro dele.
        if (gUiListOpen) {
            const float panelX = (float)gFramebufferWidth - 300.0f;
            const float panelY = 56.0f;
            const float panelW = 280.0f;
            const float panelH = 360.0f;
            const float contentX = panelX + 12.0f;
            const float contentY = panelY + 52.0f;
            const float rowH = 26.0f;
            const float rowGap = 4.0f;
            const float visibleH = panelH - 68.0f;
            const float contentH = (float)gUiItems.size() * (rowH + rowGap);
            const float maxScroll = std::max(0.0f, contentH - visibleH);
            gUiListScroll = std::max(0.0f, std::min(gUiListScroll, maxScroll));

            // Renderizar o painel da lista, desenhando retângulos para o fundo e o conteúdo, bem como o título "LISTA".
            drawUiRect(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, panelX, panelY, panelW, panelH, glm::vec4(0.10f, 0.12f, 0.16f, 0.96f));
            drawUiRect(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, panelX + 2.0f, panelY + 2.0f, panelW - 4.0f, panelH - 4.0f, glm::vec4(0.06f, 0.07f, 0.10f, 1.0f));
            drawUiText(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, "LISTA", panelX + 16.0f, panelY + 16.0f, 3.2f, glm::vec4(0.95f, 0.95f, 0.98f, 1.0f));
            drawUiText(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, "", panelX + 16.0f, panelY + 34.0f, 2.0f, glm::vec4(0.72f, 0.75f, 0.80f, 1.0f));

            // Renderizar os itens da lista, aplicando o teste de recorte (scissor test) para garantir que apenas os itens visíveis dentro do painel sejam desenhados.
            glEnable(GL_SCISSOR_TEST);
            glScissor((GLint)panelX + 8, (GLint)((float)gFramebufferHeight - (panelY + panelH) + 8.0f), (GLsizei)panelW - 16, (GLsizei)visibleH - 8);

            // Renderizar cada item da lista, desenhando retângulos e textos correspondentes, e aplicando a rolagem da lista.
            for (std::size_t i = 0; i < gUiItems.size(); ++i) {
                float rowY = contentY + (float)i * (rowH + rowGap) - gUiListScroll;
                if (rowY + rowH < contentY - 24.0f || rowY > contentY + visibleH) continue;
                drawUiRect(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, contentX, rowY, panelW - 24.0f, rowH, glm::vec4(0.18f, 0.20f, 0.26f, 0.94f));
                drawUiText(uiVao, uiVbo, uiEbo, uiShader.ID, uiProjection, gUiItems[i], contentX + 12.0f, rowY + 8.0f, 2.6f, glm::vec4(0.98f, 0.98f, 1.0f, 1.0f));
            }

            // Desabilitar o teste de recorte (scissor test) após renderizar os itens da lista.
            glDisable(GL_SCISSOR_TEST);
        }

        // Processar a entrada do mouse para interações com a interface do usuário, incluindo cliques em botões e seleção de itens da lista.
        bool uiLeftDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (uiLeftDown && !prevUiLeftDown) {
            double mouseX = 0.0;
            double mouseY = 0.0;
            glfwGetCursorPos(window, &mouseX, &mouseY);
            float fx = (float)mouseX;
            float fy = (float)mouseY;

            // Verificar se o clique do mouse ocorreu dentro do botão de logout ou do botão de lista, e atualizar o estado da interface do usuário de acordo.
            if (pointInRect(fx, fy, 18.0f, (float)gFramebufferHeight - 48.0f, 160.0f, 30.0f)) {
                gUiLogoutRequested = true;
            } else if (pointInRect(fx, fy, (float)gFramebufferWidth - 150.0f - 18.0f, 18.0f, 150.0f, 30.0f)) {
                gUiListOpen = !gUiListOpen;
                gUiListScroll = 0.0f;
                firstMouse = true;
            } else if (gUiListOpen) {
                const float panelX = (float)gFramebufferWidth - 300.0f;
                const float panelY = 56.0f;
                const float panelW = 280.0f;
                const float panelH = 360.0f;
                const float contentX = panelX + 12.0f;
                const float contentY = panelY + 52.0f;
                const float rowH = 26.0f;
                const float rowGap = 4.0f;
                const float visibleH = panelH - 68.0f;
                const float contentH = (float)gUiItems.size() * (rowH + rowGap);
                const float maxScroll = std::max(0.0f, contentH - visibleH);
                gUiListScroll = std::max(0.0f, std::min(gUiListScroll, maxScroll));

                // Se a bounding box do edifício for válida e a geometria do humano estiver pronta, calcular o caminho para o item da lista clicado.
                if (buildingBounds.valid && gHumanGeometryCacheReady) {
                    glm::vec3 humanFeetLocal = gHumanBaseLocalCache + gHumanLocalPos;

                    // Iterar sobre os itens da lista e verificar se o clique do mouse ocorreu dentro de algum item, calculando o caminho para o item selecionado.
                    for (std::size_t i = 0; i < gUiItems.size(); ++i) {
                        float rowY = contentY + (float)i * (rowH + rowGap) - gUiListScroll;
                        if (rowY + rowH < contentY - 24.0f || rowY > contentY + visibleH) continue;
                        if (!pointInRect(fx, fy, contentX, rowY, panelW - 24.0f, rowH)) continue;

                        // Se o item da lista for clicado, procurar o objeto correspondente na cena do edifício e calcular o caminho para ele.
                        const std::string targetName = gUiItems[i];
                        auto targetIt = buildingScene.objects.find(targetName);
                        if (targetIt != buildingScene.objects.end() && targetIt->second.bounds.valid) {
                            const LoadedObjModel& targetObj = targetIt->second;
                            glm::vec3 targetCenter((targetObj.bounds.min.x + targetObj.bounds.max.x) * 0.5f,
                                                   targetObj.bounds.min.y,
                                                   (targetObj.bounds.min.z + targetObj.bounds.max.z) * 0.5f);

                            // Calcular o caminho para o centro do objeto alvo, armazenando os pontos do caminho e atualizando o estado do caminho ativo.
                            std::vector<glm::vec3> newPath;
                            if (buildPathToTarget(buildingBounds, humanFeetLocal, targetCenter, newPath)) {
                                gActivePathPoints = std::move(newPath);
                                gActivePathTargetName = targetName;
                                gActivePathValid = true;
                                std::cout << "[viewer] Caminho calculado para " << targetName << " com " << gActivePathPoints.size() << " pontos" << std::endl;
                            } else {
                                gActivePathPoints.clear();
                                gActivePathTargetName = targetName;
                                gActivePathValid = false;
                                std::cerr << "[viewer] Nao foi possivel calcular caminho para " << targetName << std::endl;
                            }
                        }
                        break;
                    }
                }
            }
        }
        // Atualizar o estado anterior do botão esquerdo do mouse para detectar cliques no próximo frame.
        prevUiLeftDown = uiLeftDown;

        // Renderizar o próximo frame, habilitando o teste de profundidade, trocando os buffers da janela e processando eventos do GLFW.
        glEnable(GL_DEPTH_TEST);
        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    // Limpar os recursos do OpenGL antes de encerrar o programa.
    glDeleteBuffers(1, &uiEbo);
    glDeleteBuffers(1, &uiVbo);
    glDeleteVertexArrays(1, &uiVao);
    glDeleteBuffers(1, &pathVbo);
    glDeleteVertexArrays(1, &pathVao);

    // Encerrar o GLFW e libertar os recursos associados à janela e ao contexto OpenGL. 
    glfwTerminate();
    return 0;
}
