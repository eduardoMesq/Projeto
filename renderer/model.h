// Representação mínima de uma malha OpenGL usada pelo carregador OBJ.
// Guarda vértices/índices no CPU, envia-os para VAO/VBO/EBO e expõe draw().
#pragma once
#include <vector>
#include <cstddef> // offsetof
#include <utility> // std::move
#include <glm/glm.hpp>
#include <GL/glew.h>

// Modelo mínimo para renderização.
// Estrutura típica OpenGL:
// - CPU: vertices/indices (std::vector)
// - GPU: VAO/VBO/EBO (buffers)
class Model {
public:
    // Estrutura de vértice (layout intercalado): posição, normal e coordenadas UV.
    // Nota: o layout deve corresponder ao que o shader espera (locations 0/1/2 em upload()).
    struct Vertex { glm::vec3 pos; glm::vec3 normal; glm::vec2 uv; };

    // VAO/VBO/EBO OpenGL.
    GLuint vao = 0, vbo = 0, ebo = 0;

    // Dados da malha no CPU.
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;

    // Construtor, destrutor e operadores de movimento.
    Model() = default;
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&& other) noexcept { *this = std::move(other); }
    Model& operator=(Model&& other) noexcept {
        if (this != &other) {
            destroy();
            vao = other.vao;
            vbo = other.vbo;
            ebo = other.ebo;
            vertices = std::move(other.vertices);
            indices = std::move(other.indices);
            other.vao = other.vbo = other.ebo = 0;
        }
        return *this;
    }
    ~Model(){ destroy(); }

    // Cria VAO/VBO/EBO e envia os dados CPU -> GPU.
    // Pré-condição: vertices e indices preenchidos.
    void upload(){
        if(vertices.empty()||indices.empty()) return;

        // Cria VAO/VBO/EBO e envia dados para GPU.
        glGenVertexArrays(1,&vao);
        glGenBuffers(1,&vbo);
        glGenBuffers(1,&ebo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER, vertices.size()*sizeof(Vertex), vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size()*sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

        // Configura os atributos de vértice (layout intercalado).
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,uv));
        glBindVertexArray(0);
    }

    // Desenha a malha com os índices atuais.
    void draw() const {
        if(vao) {
            glBindVertexArray(vao);
            glDrawElements(GL_TRIANGLES,(GLsizei)indices.size(),GL_UNSIGNED_INT,0);
            glBindVertexArray(0);
        }
    }

    // Liberta recursos da GPU.
    void destroy(){
        if(vao){
            glDeleteVertexArrays(1,&vao);
            glDeleteBuffers(1,&vbo);
            glDeleteBuffers(1,&ebo);
            vao=vbo=ebo=0;
        }
    }
};
