// Implementação do carregador OBJ/MTL usado pela cena e pelo humano.
// O ficheiro suporta múltiplos objetos, materiais básicos e recalcula normais suaves
// quando necessário para manter a iluminação consistente.

#include "obj_loader.h"

#include <fstream>
#include <sstream>
#include <iostream>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <limits>
#include <algorithm>

// Hashing simples para IdTriple (v/vt/vn) e PosKey (posição quantizada).
namespace {
struct IdTriple {
    int v = -1;
    int vt = -1;
    int vn = -1;
    bool operator==(const IdTriple& o) const { return v == o.v && vt == o.vt && vn == o.vn; }
};

// Hashing simples para IdTriple (v/vt/vn) e PosKey (posição quantizada).
struct TripleHasher {
    size_t operator()(const IdTriple& t) const {
        // Hash simples (suficiente para índices pequenos)
        return (static_cast<size_t>(t.v) * 73856093u) ^ (static_cast<size_t>(t.vt) * 19349663u) ^ (static_cast<size_t>(t.vn) * 83492791u);
    }
};

// Recalcula normais "smooth" por posição.
// Razão: em OBJ é comum a mesma posição aparecer duplicada (por UV seams, grupos, etc.).
// Se confiarmos cegamente em vn (ou se algumas faces não tiverem vn), pode aparecer
// um aspeto de "vários objetos" com iluminação diferente.
//
// Estratégia: acumular normais por posição (quantizada) e depois atribuir a todos os
// vértices que partilham a mesma posição.
struct PosKey {
    int32_t x;
    int32_t y;
    int32_t z;
    bool operator==(const PosKey& o) const { return x == o.x && y == o.y && z == o.z; }
};

// Hashing simples para IdTriple (v/vt/vn) e PosKey (posição quantizada).
struct PosKeyHasher {
    size_t operator()(const PosKey& k) const {
        return (static_cast<size_t>(k.x) * 73856093u) ^ (static_cast<size_t>(k.y) * 19349663u) ^ (static_cast<size_t>(k.z) * 83492791u);
    }
};

// Quantiza uma posição para um PosKey (para acumular normais).
static PosKey makePosKey(const glm::vec3& p) {
    // Quantização (tolerância). Se precisares de mais/menos suavização, ajusta este fator.
    // 1e5 significa ~0.00001 unidades.
    const float q = 100000.0f;
    return PosKey{
        (int32_t)std::lround(p.x * q),
        (int32_t)std::lround(p.y * q),
        (int32_t)std::lround(p.z * q)
    };
}

// Recalcula normais suaves por posição para evitar iluminação partida em seams.
static void recomputeSmoothNormalsByPosition(Model& model) {
    // Suaviza normais por posição para evitar iluminação partida em seams.
    if (model.vertices.empty() || model.indices.size() < 3) return;

    // Acumula normais por posição (quantizada).
    std::unordered_map<PosKey, glm::vec3, PosKeyHasher> normalAccum;
    normalAccum.reserve(model.vertices.size());

    // Acumula normais por posição (quantizada).
    for (size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        unsigned int ia = model.indices[i];
        unsigned int ib = model.indices[i + 1];
        unsigned int ic = model.indices[i + 2];
        if (ia >= model.vertices.size() || ib >= model.vertices.size() || ic >= model.vertices.size()) continue;

        const glm::vec3& a = model.vertices[ia].pos;
        const glm::vec3& b = model.vertices[ib].pos;
        const glm::vec3& c = model.vertices[ic].pos;

        glm::vec3 e1 = b - a;
        glm::vec3 e2 = c - a;
        glm::vec3 fn = glm::cross(e1, e2);
        float len2 = glm::dot(fn, fn);
        if (len2 < 1e-18f) continue;
        fn = fn / std::sqrt(len2);

        normalAccum[makePosKey(a)] += fn;
        normalAccum[makePosKey(b)] += fn;
        normalAccum[makePosKey(c)] += fn;
    }

    // Só preenche normais em falta (normal = (0,0,0)).
    // Se o OBJ já traz vn, respeitamos para manter arestas "hard" e o look do Blender.
    for (auto& v : model.vertices) {
        if (glm::dot(v.normal, v.normal) > 1e-12f) {
            continue;
        }
        auto it = normalAccum.find(makePosKey(v.pos));
        if (it == normalAccum.end()) {
            v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
            continue;
        }
        glm::vec3 n = it->second;
        float len2 = glm::dot(n, n);
        if (len2 < 1e-18f) {
            v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
        } else {
            v.normal = n / std::sqrt(len2);
        }
    }
}

// Funções auxiliares para manipular paths e carregar MTL.
static std::string dirnameOf(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    if (pos == std::string::npos) return std::string();
    return path.substr(0, pos);
}

// Junta um diretório e um ficheiro, adicionando '/' se necessário.
static std::string joinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    char last = dir.back();
    if (last == '/' || last == '\\') return dir + file;
    return dir + "/" + file;
}

// Carrega um ficheiro MTL e devolve um mapa de materiais.
static std::unordered_map<std::string, ObjMaterial> parseMtlFile(const std::string& mtlPath) {
    std::unordered_map<std::string, ObjMaterial> materials;

    // Parser MTL minimalista: lê apenas newmtl + Ka/Kd/Ks/Ns + d/Tr.
    std::ifstream in(mtlPath);
    if (!in.is_open()) {
        std::cerr << "[obj_loader] Falha ao abrir MTL: " << mtlPath << std::endl;
        return materials;
    }

    // Estado do material corrente.
    ObjMaterial current;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        std::string tok;
        ss >> tok;
        if (tok == "newmtl") {
            if (current.valid) {
                materials[current.name] = current;
            }
            current = ObjMaterial{};
            ss >> current.name;
            current.valid = !current.name.empty();
        } else if (tok == "Ka") {
            ss >> current.Ka.r >> current.Ka.g >> current.Ka.b;
        } else if (tok == "Kd") {
            ss >> current.Kd.r >> current.Kd.g >> current.Kd.b;
        } else if (tok == "Ks") {
            ss >> current.Ks.r >> current.Ks.g >> current.Ks.b;
        } else if (tok == "Ns") {
            ss >> current.Ns;
        } else if (tok == "d") {
            ss >> current.opacity;
        } else if (tok == "Tr") {
            float transparency = 0.0f;
            ss >> transparency;
            current.opacity = 1.0f - transparency;
        }
    }

    if (current.valid) {
        materials[current.name] = current;
    }

    return materials;
}
}

// Estado de construção de um objeto corrente (para acumular vértices e faces).
struct ObjBuildState {
    LoadedObjModel model;
    std::unordered_map<IdTriple, unsigned int, TripleHasher> cache;
    std::string activeMaterialName;
};

// Fecha um objeto corrente: bounds, normais, upload e material final.
static void finalizeObject(const std::string& name,
                           ObjBuildState& state,
                           const std::unordered_map<std::string, ObjMaterial>& materials,
                           LoadedObjScene& scene) {
    // Fecha um objeto corrente: bounds, normais, upload e material final.
    if (state.model.model.vertices.empty() || state.model.model.indices.empty()) {
        return;
    }

    // Calcula bounds do objeto.
    glm::vec3 mn(std::numeric_limits<float>::max());
    glm::vec3 mx(-std::numeric_limits<float>::max());
    for (const auto& v : state.model.model.vertices) {
        mn = glm::min(mn, v.pos);
        mx = glm::max(mx, v.pos);
    }
    state.model.bounds.min = mn;
    state.model.bounds.max = mx;
    state.model.bounds.valid = true;

    // Recalcula normais suaves por posição para evitar iluminação partida em seams.
    recomputeSmoothNormalsByPosition(state.model.model);
    state.model.model.upload();

    // Fallback material
    if (!state.model.material.valid && !materials.empty()) {
        auto it = materials.find(state.activeMaterialName);
        if (it != materials.end()) {
            state.model.material = it->second;
        } else if (materials.size() == 1) {
            state.model.material = materials.begin()->second;
        }
    }
    if (!state.model.material.valid) {
        state.model.material.valid = true;
    }

    scene.objects[name] = std::move(state.model);
}

LoadedObjScene loadObjSceneWithMtl(const std::string& objPath) {
    // Carrega um OBJ com vários objetos e associa-lhes materiais MTL.
    LoadedObjScene scene;

    // Abre o ficheiro OBJ.
    std::ifstream in(objPath);
    if (!in.is_open()) {
        std::cerr << "[obj_loader] Falha ao abrir OBJ: " << objPath << std::endl;
        return scene;
    }

    // Diretório do OBJ para procurar o MTL.
    const std::string objDir = dirnameOf(objPath);

    // Dados temporários para construir a cena.
    std::vector<glm::vec3> positions;
    std::vector<glm::vec2> texcoords;
    std::vector<glm::vec3> normals;
    positions.reserve(10000);
    texcoords.reserve(10000);
    normals.reserve(10000);

    // Nome do ficheiro MTL e mapa de materiais carregados.
    std::string mtlFileName;
    std::unordered_map<std::string, ObjMaterial> materials;

    // Estado de construção do objeto corrente.
    std::string currentName = "default";
    ObjBuildState state;

    // Lê o ficheiro OBJ linha a linha.
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        std::string tok;
        ss >> tok;
        if (tok == "#") {
            continue;
        } else if (tok == "mtllib") {
            std::string rest;
            std::getline(ss, rest);
            rest.erase(rest.begin(), std::find_if(rest.begin(), rest.end(), [](unsigned char ch){ return !std::isspace(ch); }));
            mtlFileName = rest;
            if (!mtlFileName.empty()) {
                std::string fullMtl = joinPath(objDir, mtlFileName);
                materials = parseMtlFile(fullMtl);
                // Fallback: se o nome no OBJ nao existir, usar teste.mtl na mesma pasta.
                if (materials.empty()) {
                    std::string fallbackMtl = joinPath(objDir, "teste.mtl");
                    materials = parseMtlFile(fallbackMtl);
                }
            }
        } else if (tok == "o" || tok == "g") {
            // Um novo nome de objeto/groupe termina a malha anterior.
            std::string newName;
            std::getline(ss, newName);
            newName.erase(newName.begin(), std::find_if(newName.begin(), newName.end(), [](unsigned char ch){ return !std::isspace(ch); }));
            if (newName.empty()) newName = "default";

            // finalizar objeto anterior
            finalizeObject(currentName, state, materials, scene);

            // reset estado para novo objeto
            state = ObjBuildState{};
            currentName = newName;
        } else if (tok == "usemtl") {
            // Mudança de material dentro do mesmo objeto: cria sub-malha separada.
            std::string newMat;
            ss >> newMat;
            // Se já temos faces neste sub-objeto, finalizar e iniciar outro para este material.
            if (!state.model.model.indices.empty()) {
                std::string suffix = state.activeMaterialName.empty() ? "mat" : state.activeMaterialName;
                finalizeObject(currentName + "::" + suffix, state, materials, scene);
                state = ObjBuildState{};
            }
            state.activeMaterialName = newMat;
            auto it = materials.find(state.activeMaterialName);
            if (it != materials.end()) {
                state.model.material = it->second;
            } else {
                state.model.material.name = state.activeMaterialName;
                state.model.material.valid = false;
            }
        } else if (tok == "v") {
            // Posição de vértice no espaço do modelo.
            float x, y, z;
            ss >> x >> y >> z;
            positions.emplace_back(x, y, z);
        } else if (tok == "vt") {
            // Coordenada de textura, guardada para compatibilidade com o formato.
            float u, v;
            ss >> u >> v;
            texcoords.emplace_back(u, v);
        } else if (tok == "vn") {
            // Normal explícita vinda do ficheiro.
            float x, y, z;
            ss >> x >> y >> z;
            normals.emplace_back(x, y, z);
        } else if (tok == "f") {
            // Faces trianguladas por fan para suportar polígonos com mais de 3 vértices.
            std::vector<std::string> faceTokens;
            std::string ft;
            while (ss >> ft) faceTokens.push_back(ft);
            if (faceTokens.size() < 3) continue;

            // Converte os tokens da face em índices de vértice, normal e UV.
            std::vector<unsigned int> faceIndices;
            faceIndices.reserve(faceTokens.size());

            // Para cada token da face, extrai v/vt/vn e cria um vértice único.
            for (const auto& fTok : faceTokens) {
                IdTriple tri;
                std::vector<std::string> comps;
                std::stringstream fs(fTok);
                std::string c;
                while (std::getline(fs, c, '/')) comps.push_back(c);

                // OBJ usa índices 1-based, e negativos contam a partir do final.
                if (!comps.empty() && !comps[0].empty()) tri.v = std::stoi(comps[0]) - 1;
                if (comps.size() > 1 && !comps[1].empty()) tri.vt = std::stoi(comps[1]) - 1;
                if (comps.size() > 2 && !comps[2].empty()) tri.vn = std::stoi(comps[2]) - 1;

                // Verifica se já temos este vértice no cache; caso contrário, cria um novo.
                auto it = state.cache.find(tri);
                unsigned int vidx;
                if (it == state.cache.end()) {
                    Model::Vertex vtx{};
                    vtx.pos = (tri.v >= 0 && tri.v < (int)positions.size()) ? positions[tri.v] : glm::vec3(0.0f);
                    vtx.uv = (tri.vt >= 0 && tri.vt < (int)texcoords.size()) ? texcoords[tri.vt] : glm::vec2(0.0f);
                    vtx.normal = (tri.vn >= 0 && tri.vn < (int)normals.size()) ? glm::normalize(normals[tri.vn]) : glm::vec3(0.0f);

                    state.model.model.vertices.push_back(vtx);
                    vidx = (unsigned int)state.model.model.vertices.size() - 1;
                    state.cache[tri] = vidx;
                } else {
                    vidx = it->second;
                }
                faceIndices.push_back(vidx);
            }

            // Triangula a face em fan (v0, v1, v2), (v0, v2, v3), ...
            for (size_t i = 1; i + 1 < faceIndices.size(); ++i) {
                state.model.model.indices.push_back(faceIndices[0]);
                state.model.model.indices.push_back(faceIndices[i]);
                state.model.model.indices.push_back(faceIndices[i + 1]);
            }
        }
    }

    // Finaliza o último objeto após terminar de ler o ficheiro.
    if (!state.activeMaterialName.empty()) {
        finalizeObject(currentName + "::" + state.activeMaterialName, state, materials, scene);
    } else {
        finalizeObject(currentName, state, materials, scene);
    }
    return scene;
}

// Carrega um OBJ e devolve o primeiro objeto encontrado (para compatibilidade com versões antigas).
LoadedObjModel loadObjWithMtl(const std::string& objPath) {
    // Versão simplificada: devolve o primeiro objeto carregado da cena.
    LoadedObjScene scene = loadObjSceneWithMtl(objPath);
    if (!scene.objects.empty()) {
        return std::move(scene.objects.begin()->second);
    }
    return LoadedObjModel{};
}
