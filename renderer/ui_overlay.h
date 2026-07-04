// Declarações da camada de UI 2D desenhada por cima da cena 3D.

#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>

// Estrutura que representa a malha de texto da UI.
struct UiTextMesh {
    std::vector<float> vertices;
    std::vector<unsigned int> indices;
};

// Função que constrói a malha de texto da UI a partir de uma string, posição e escala.
UiTextMesh buildUiTextMesh(const std::string& text, float x, float y, float scale);
void drawUiRect(GLuint vao, GLuint vbo, GLuint ebo, GLuint program, const glm::mat4& projection, float x, float y, float w, float h, const glm::vec4& color);
void drawUiText(GLuint vao, GLuint vbo, GLuint ebo, GLuint program, const glm::mat4& projection, const std::string& text, float x, float y, float scale, const glm::vec4& color);
