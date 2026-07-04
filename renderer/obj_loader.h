// Contrato do carregador OBJ/MTL usado pela cena do edifício e pelo humano.
// Expõe bounds, material básico e a versão em cena com vários objetos.
#pragma once

#include <string>
#include <unordered_map>
#include <glm/glm.hpp>
#include "model.h"

// Bounding box axis-aligned (AABB) de uma malha em espaço local do modelo.
struct MeshBounds {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    bool valid = false;
};

// Material básico do formato MTL (subset): Ka/Kd/Ks/Ns.
struct ObjMaterial {
    std::string name;
    glm::vec3 Ka{1.0f, 1.0f, 1.0f};
    glm::vec3 Kd{0.8f, 0.8f, 0.8f};
    glm::vec3 Ks{0.5f, 0.5f, 0.5f};
    float Ns = 32.0f; // shininess
    float opacity = 1.0f;
    bool valid = false;
};

struct LoadedObjModel {
    Model model;
    MeshBounds bounds;
    ObjMaterial material; // material ativo (primeiro usemtl encontrado; fallback: Material do MTL ou default)
};

// Cena OBJ com multiplos objetos (definidos por 'o' ou 'g').
struct LoadedObjScene {
    std::unordered_map<std::string, LoadedObjModel> objects;
};

// Carrega um OBJ e, se existir mtllib/usemtl, carrega também o MTL (Ka/Kd/Ks/Ns).
// Suporta faces no formato: v, v/vt, v//vn, v/vt/vn.
// Carrega OBJ e, se existir, o respetivo MTL.
// Retorna o Model pronto (VAO/VBO/EBO criado) + bounds + material básico.
LoadedObjModel loadObjWithMtl(const std::string& objPath);

// Carrega um OBJ com multiplos objetos (o/g) + MTL.
// Cada objeto gera um LoadedObjModel separado dentro de LoadedObjScene.
LoadedObjScene loadObjSceneWithMtl(const std::string& objPath);
