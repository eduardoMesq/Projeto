// Funções utilitárias para desenhar a interface 2D por cima da cena 3D.
// Inclui a grelha de glyphs, retângulos planos e texto simples para botões,
// painéis e listas.

#include "ui_overlay.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cctype>

// Funções auxiliares para construir a malha de texto a partir de uma string.
namespace {

// Retorna a grelha de 5x7 pixels para o caractere dado. 
std::array<std::string, 7> glyphFor(char input) {
    // Pequena fonte em grelha para desenhar texto com triângulos.
    char c = static_cast<char>(std::toupper(static_cast<unsigned char>(input)));
    switch (c) {
        case 'A': return {"01110","10001","10001","11111","10001","10001","10001"};
        case 'B': return {"11110","10001","10001","11110","10001","10001","11110"};
        case 'C': return {"01111","10000","10000","10000","10000","10000","01111"};
        case 'D': return {"11110","10001","10001","10001","10001","10001","11110"};
        case 'E': return {"11111","10000","10000","11110","10000","10000","11111"};
        case 'F': return {"11111","10000","10000","11110","10000","10000","10000"};
        case 'G': return {"01111","10000","10000","10011","10001","10001","01111"};
        case 'H': return {"10001","10001","10001","11111","10001","10001","10001"};
        case 'I': return {"11111","00100","00100","00100","00100","00100","11111"};
        case 'J': return {"00111","00010","00010","00010","10010","10010","01100"};
        case 'K': return {"10001","10010","10100","11000","10100","10010","10001"};
        case 'L': return {"10000","10000","10000","10000","10000","10000","11111"};
        case 'M': return {"10001","11011","10101","10101","10001","10001","10001"};
        case 'N': return {"10001","11001","10101","10011","10001","10001","10001"};
        case 'O': return {"01110","10001","10001","10001","10001","10001","01110"};
        case 'P': return {"11110","10001","10001","11110","10000","10000","10000"};
        case 'Q': return {"01110","10001","10001","10001","10101","10010","01101"};
        case 'R': return {"11110","10001","10001","11110","10100","10010","10001"};
        case 'S': return {"01111","10000","10000","01110","00001","00001","11110"};
        case 'T': return {"11111","00100","00100","00100","00100","00100","00100"};
        case 'U': return {"10001","10001","10001","10001","10001","10001","01110"};
        case 'V': return {"10001","10001","10001","10001","01010","01010","00100"};
        case 'W': return {"10001","10001","10001","10101","10101","11011","10001"};
        case 'X': return {"10001","01010","01010","00100","01010","01010","10001"};
        case 'Y': return {"10001","01010","00100","00100","00100","00100","00100"};
        case 'Z': return {"11111","00001","00010","00100","01000","10000","11111"};
        case '0': return {"01110","10001","10011","10101","11001","10001","01110"};
        case '1': return {"00100","01100","00100","00100","00100","00100","01110"};
        case '2': return {"01110","10001","00001","00010","00100","01000","11111"};
        case '3': return {"11110","00001","00001","01110","00001","00001","11110"};
        case '4': return {"00010","00110","01010","10010","11111","00010","00010"};
        case '5': return {"11111","10000","10000","11110","00001","00001","11110"};
        case '6': return {"01110","10000","10000","11110","10001","10001","01110"};
        case '7': return {"11111","00001","00010","00100","01000","01000","01000"};
        case '8': return {"01110","10001","10001","01110","10001","10001","01110"};
        case '9': return {"01110","10001","10001","01111","00001","00001","01110"};
        case '.': return {"00000","00000","00000","00000","00000","00100","00100"};
        case ':': return {"00000","00100","00100","00000","00100","00100","00000"};
        case '-': return {"00000","00000","00000","11111","00000","00000","00000"};
        case '_': return {"00000","00000","00000","00000","00000","00000","11111"};
        case '(': return {"00010","00100","01000","01000","01000","00100","00010"};
        case ')': return {"01000","00100","00010","00010","00010","00100","01000"};
        case '/': return {"00001","00010","00100","01000","10000","00000","00000"};
        case ' ': return {"00000","00000","00000","00000","00000","00000","00000"};
        default: return {"01110","10001","00010","00100","00100","00000","00100"};
    }
}

// Adiciona os vértices e índices para o glyph do caractere dado à malha de texto.
void appendGlyph(std::vector<float>& vertices, std::vector<unsigned int>& indices, float x, float y, float scale, char c) {
    // Cada pixel activo do glyph transforma-se num quadrado com dois triângulos.
    auto glyph = glyphFor(c);
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if (glyph[row][col] != '1') continue;
            float px = x + col * scale;
            float py = y + row * scale;
            unsigned int base = static_cast<unsigned int>(vertices.size() / 2);
            vertices.push_back(px);
            vertices.push_back(py);
            vertices.push_back(px + scale);
            vertices.push_back(py);
            vertices.push_back(px + scale);
            vertices.push_back(py + scale);
            vertices.push_back(px);
            vertices.push_back(py + scale);
            indices.push_back(base + 0);
            indices.push_back(base + 1);
            indices.push_back(base + 2);
            indices.push_back(base + 0);
            indices.push_back(base + 2);
            indices.push_back(base + 3);
        }
    }
}

}

// Monta a malha de texto para ser desenhada pela UI 2D.
UiTextMesh buildUiTextMesh(const std::string& text, float x, float y, float scale) {
    UiTextMesh mesh;
    float cursorX = x;
    for (char c : text) {
        if (c == '\n') {
            cursorX = x;
            y += scale * 9.0f;
            continue;
        }
        appendGlyph(mesh.vertices, mesh.indices, cursorX, y, scale, c);
        cursorX += scale * 6.0f;
    }
    return mesh;
}

// Desenha um retângulo preenchido na UI 2D
void drawUiRect(GLuint vao, GLuint vbo, GLuint ebo, GLuint program, const glm::mat4& projection, float x, float y, float w, float h, const glm::vec4& color) {
    // Desenha um retângulo preenchido para botões e painéis.
    float verts[8] = {
        x,     y,
        x + w, y,
        x + w, y + h,
        x,     y + h
    };
    // Índices para dois triângulos que formam o retângulo.
    unsigned int idx[6] = {0, 1, 2, 0, 2, 3};
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_DYNAMIC_DRAW);
    glUseProgram(program);
    glUniformMatrix4fv(glGetUniformLocation(program, "projection"), 1, GL_FALSE, &projection[0][0]);
    glUniform4f(glGetUniformLocation(program, "uiColor"), color.r, color.g, color.b, color.a);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
}

void drawUiText(GLuint vao, GLuint vbo, GLuint ebo, GLuint program, const glm::mat4& projection, const std::string& text, float x, float y, float scale, const glm::vec4& color) {
    // Envia a malha do texto para a GPU e desenha-a sobre a cena.
    UiTextMesh mesh = buildUiTextMesh(text, x, y, scale);
    if (mesh.vertices.empty()) return;
    // Configura os buffers de vértices e índices para o texto.
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(float)), mesh.vertices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(unsigned int)), mesh.indices.data(), GL_DYNAMIC_DRAW);
    glUseProgram(program);
    glUniformMatrix4fv(glGetUniformLocation(program, "projection"), 1, GL_FALSE, &projection[0][0]);
    glUniform4f(glGetUniformLocation(program, "uiColor"), color.r, color.g, color.b, color.a);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.indices.size()), GL_UNSIGNED_INT, nullptr);
}
