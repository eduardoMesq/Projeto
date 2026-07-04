// Ecrã de autenticação inicial com criação de utilizador e login local.
// Este módulo desenha a UI de entrada, lê/escreve a base de dados simples
// auth_users.db e devolve controlo ao visualizador quando o login é aceite.

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include "auth_ui.h"

#include "shader.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

// Funções auxiliares e estado local do ecrã de autenticação.
namespace {

// Estrutura de estado da sessão de login.
struct AuthState {
    std::string username;
    std::string password;
    std::string status;
    bool editingPassword = false;
    bool loggedIn = false;
    bool requestClose = false;
    bool enterWasDown = false;
    bool backspaceWasDown = false;
    bool tabWasDown = false;
};

// Ponteiro global para o estado da sessão de login, usado pelo callback de input.
static AuthState* gAuthState = nullptr;

// Remove espaços em branco do início e do fim de uma string.
static std::string trimCopy(const std::string& s) {
    std::size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return std::string();
    std::size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

// Remove caracteres inválidos de um campo de input (username ou password).
static std::string sanitizeField(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        if (c == '|' || c == '\n' || c == '\r') continue;
        out.push_back(c);
    }
    return out;
}

// Caminho para a base de dados local de utilizadores.
static std::string authDbPath() {
    return "auth_users.db";
}

// Lê a base de dados local de utilizadores já registados.
static std::unordered_map<std::string, std::string> loadUsers() {
    std::unordered_map<std::string, std::string> users;
    std::ifstream file(authDbPath().c_str());
    if (!file.is_open()) return users;

    std::string line;
    while (std::getline(file, line)) {
        std::size_t sep = line.find('|');
        if (sep == std::string::npos) continue;
        std::string username = trimCopy(line.substr(0, sep));
        std::string password = line.substr(sep + 1);
        if (!username.empty()) {
            users[username] = password;
        }
    }
    return users;
}

// Acrescenta um novo utilizador à base de dados local.
static bool saveUser(const std::string& username, const std::string& password) {
    std::ofstream file(authDbPath().c_str(), std::ios::app);
    if (!file.is_open()) return false;
    file << sanitizeField(username) << '|' << sanitizeField(password) << '\n';
    return true;
}

// Verifica se um utilizador já existe na base de dados local.
static bool userExists(const std::string& username) {
    const auto users = loadUsers();
    return users.find(username) != users.end();
}

// Verifica se o username e password correspondem a um utilizador existente.
static bool authenticate(const std::string& username, const std::string& password) {
    const auto users = loadUsers();
    auto it = users.find(username);
    return it != users.end() && it->second == password;
}

// Decide entre autenticar um utilizador existente ou criar um novo.
static void ensureUserExists(const std::string& username, const std::string& password, AuthState& state) {
    if (userExists(username)) {
        if (authenticate(username, password)) {
            state.status = "LOGIN OK";
            state.loggedIn = true;
            state.requestClose = true;
        } else {
            state.status = "SENHA INVÁLIDA";
        }
    } else {
        if (saveUser(username, password)) {
            state.status = "USUÁRIO CRIADO";
            state.loggedIn = true;
            state.requestClose = true;
        } else {
            state.status = "FALHA AO SALVAR";
        }
    }
}

// Converte uma string para maiúsculas ASCII.
static std::string toUpperAscii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

// Descrição 5x7 de cada carácter desenhado na UI.
static std::array<std::string, 7> glyphFor(char input) {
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
        case ':': return {"00000","00100","00100","00000","00100","00100","00000"};
        case '.': return {"00000","00000","00000","00000","00000","00100","00100"};
        case ',': return {"00000","00000","00000","00000","00000","00100","01000"};
        case '!': return {"00100","00100","00100","00100","00100","00000","00100"};
        case '?': return {"01110","10001","00001","00010","00100","00000","00100"};
        case '/': return {"00001","00010","00100","01000","10000","00000","00000"};
        case '=': return {"00000","11111","00000","11111","00000","00000","00000"};
        case '+': return {"00000","00100","00100","11111","00100","00100","00000"};
        case '-': return {"00000","00000","00000","11111","00000","00000","00000"};
        case '_': return {"00000","00000","00000","00000","00000","00000","11111"};
        case '(': return {"00010","00100","01000","01000","01000","00100","00010"};
        case ')': return {"01000","00100","00010","00010","00010","00100","01000"};
        case ' ': return {"00000","00000","00000","00000","00000","00000","00000"};
        case '#': return {"01010","11111","01010","01010","11111","01010","01010"};
        default: return {"01110","10001","00010","00100","00100","00000","00100"};
    }
}

// Converte um glyph textual em dois triângulos por pixel activo.
static void appendGlyphTriangles(std::vector<float>& vertices, std::vector<unsigned int>& indices, float x, float y, float scale, char c) {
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

// Desenha uma caixa simples para campos, cartões e botões.
static void drawFilledRect(GLuint vao, GLuint vbo, GLuint ebo, Shader& shader, const glm::mat4& projection, float x, float y, float w, float h, const glm::vec4& color) {
    float verts[8] = {
        x,     y,
        x + w, y,
        x + w, y + h,
        x,     y + h
    };
    unsigned int idx[6] = {0, 1, 2, 0, 2, 3};
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_DYNAMIC_DRAW);

    shader.use();
    shader.setMat4("projection", projection);
    shader.setVec4("uiColor", color);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
}

// Renderiza texto como uma sequência de glyphs triangulados.
static void drawText(GLuint vao, GLuint vbo, GLuint ebo, Shader& shader, const glm::mat4& projection, float x, float y, const std::string& text, const glm::vec4& color, float scale = 3.0f) {
    std::vector<float> vertices;
    std::vector<unsigned int> indices;
    vertices.reserve(text.size() * 7 * 5 * 2);
    indices.reserve(text.size() * 7 * 5 * 6);

    // Desenha cada carácter, ajustando a posição horizontal e vertical para novas linhas.
    float cursorX = x;
    for (char c : text) {
        if (c == '\n') {
            cursorX = x;
            y += scale * 9.0f;
            continue;
        }
        appendGlyphTriangles(vertices, indices, cursorX, y, scale, c);
        cursorX += scale * 6.0f;
    }

    // Se não houver caracteres, não desenhar nada.
    if (vertices.empty()) return;

    // Envia os dados para a GPU e desenha os triângulos.
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)), indices.data(), GL_DYNAMIC_DRAW);

    // Configura o shader e desenha os triângulos.
    shader.use();
    shader.setMat4("projection", projection);
    shader.setVec4("uiColor", color);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indices.size()), GL_UNSIGNED_INT, nullptr);
}

// Callback de input de caracteres, usado para preencher os campos de username e password.
static void charCallback(GLFWwindow* /*window*/, unsigned int codepoint) {
    if (!gAuthState) return;
    if (codepoint < 32 || codepoint > 126) return;
    if (codepoint == '|' ) return;
    std::string& target = gAuthState->editingPassword ? gAuthState->password : gAuthState->username;
    if (target.size() >= 32) return;
    target.push_back(static_cast<char>(codepoint));
}

static std::string maskPassword(const std::string& password) {
    return std::string(password.size(), '*');
}

}

// Função principal que executa o ecrã de autenticação, desenhando a UI e processando input.
bool runAuthScreen(GLFWwindow* window) {
    // Loop modal de autenticação: só termina quando o utilizador entra ou cancela.
    if (!window) return false;

    // Inicializa o shader e buffers para desenhar a UI.
    int width = 1280;
    int height = 720;
    glfwGetFramebufferSize(window, &width, &height);

    Shader shader("shaders/ui_2d.vs", "shaders/ui_2d.fs");

    // Configura os buffers de vértices e índices para desenhar retângulos e texto.
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, 2 * sizeof(float) * 4 * 1024, nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(unsigned int) * 1024, nullptr, GL_DYNAMIC_DRAW);

    // Estado local da sessão de login.
    AuthState state;
    gAuthState = &state;
    glfwSetCharCallback(window, charCallback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    // Variáveis para verificar o estado das teclas e botões do mouse.
    bool lastTab = false;
    bool lastEnter = false;
    bool lastBackspace = false;
    bool lastEscape = false;
    bool lastMouseLeft = false;
    bool lastMouseRight = false;

    // Loop principal do ecrã de autenticação, processando input e desenhando a UI.
    while (!glfwWindowShouldClose(window) && !state.requestClose) {
        glfwPollEvents();
        glfwGetFramebufferSize(window, &width, &height);

        // Verifica o estado atual das teclas e botões do mouse.
        bool tabDown = glfwGetKey(window, GLFW_KEY_TAB) == GLFW_PRESS;
        bool enterDown = glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_KP_ENTER) == GLFW_PRESS;
        bool backspaceDown = glfwGetKey(window, GLFW_KEY_BACKSPACE) == GLFW_PRESS;
        bool escapeDown = glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;
        bool mouseLeftDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        bool mouseRightDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;

        // Alterna entre username e password com TAB.
        if (tabDown && !lastTab) {
            state.editingPassword = !state.editingPassword;
        }
        // Apaga o último carácter do campo activo.
        if (backspaceDown && !lastBackspace) {
            std::string& target = state.editingPassword ? state.password : state.username;
            if (!target.empty()) target.pop_back();
        }
        // ESC cancela o login e sai do ecrã inicial.
        if (escapeDown && !lastEscape) {
            state.status = "CANCELADO";
            state.requestClose = true;
        }
        // Clique no campo ajusta qual deles está a ser editado.
        if ((mouseLeftDown && !lastMouseLeft) || (mouseRightDown && !lastMouseRight)) {
            int mouseButton = mouseLeftDown ? 0 : 1;
            double mx = 0.0;
            double my = 0.0;
            glfwGetCursorPos(window, &mx, &my);
            float fx = static_cast<float>(mx);
            float fy = static_cast<float>(my);
            float cardX = width * 0.18f;
            float cardY = height * 0.12f;
            float userY = height * 0.34f;
            float passY = height * 0.44f;
            float fieldW = width * 0.52f;
            float fieldH = 32.0f;
            if (fx >= cardX && fx <= cardX + fieldW && fy >= userY && fy <= userY + fieldH) {
                state.editingPassword = false;
            } else if (fx >= cardX && fx <= cardX + fieldW && fy >= passY && fy <= passY + fieldH) {
                state.editingPassword = true;
            }
            (void)mouseButton;
        }
        // ENTER tenta autenticar ou criar a conta, consoante o utilizador exista.
        if (enterDown && !lastEnter) {
            state.username = sanitizeField(trimCopy(state.username));
            state.password = sanitizeField(state.password);
            if (state.username.empty() || state.password.empty()) {
                state.status = "PREENCHER AMBOS OS CAMPOS";
            } else {
                ensureUserExists(state.username, state.password, state);
            }
        }

        // Atualiza o estado das teclas e botões para a próxima iteração.
        lastTab = tabDown;
        lastEnter = enterDown;
        lastBackspace = backspaceDown;
        lastEscape = escapeDown;
        lastMouseLeft = mouseLeftDown;
        lastMouseRight = mouseRightDown;

        // Desenha a UI de autenticação, incluindo fundo, cartão central, campos e texto.
        glViewport(0, 0, width, height);
        glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);

        glm::mat4 projection = glm::ortho(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, -1.0f, 1.0f);

        // Fundo e cartão central da interface.
        drawFilledRect(vao, vbo, ebo, shader, projection, 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), glm::vec4(0.08f, 0.09f, 0.12f, 1.0f));
        drawFilledRect(vao, vbo, ebo, shader, projection, width * 0.18f, height * 0.12f, width * 0.64f, height * 0.76f, glm::vec4(0.13f, 0.15f, 0.20f, 1.0f));
        drawFilledRect(vao, vbo, ebo, shader, projection, width * 0.18f + 2.0f, height * 0.12f + 2.0f, width * 0.64f - 4.0f, height * 0.76f - 4.0f, glm::vec4(0.06f, 0.07f, 0.10f, 1.0f));

        // Títulos, instruções e campos de entrada.
        drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.22f, "LOGIN", glm::vec4(0.95f, 0.95f, 0.95f, 1.0f), 5.0f);
        drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.30f, "USERNAME", glm::vec4(0.82f, 0.86f, 0.92f, 1.0f), 3.0f);
        drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.40f, "PASSWORD", glm::vec4(0.82f, 0.86f, 0.92f, 1.0f), 3.0f);
        drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.50f, "ENTER = LOGIN/CRIAR TAB = TROCAR CAMPO ESC = CANCELAR", glm::vec4(0.72f, 0.75f, 0.80f, 1.0f), 2.4f);
        drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.56f, "CLICAR NO CAMPO PARA EDITAR", glm::vec4(0.72f, 0.75f, 0.80f, 1.0f), 2.4f);

        // Campos de username e password, com cores diferentes dependendo de qual está ativo.
        glm::vec4 activeColor(0.22f, 0.28f, 0.42f, 1.0f);
        glm::vec4 inactiveColor(0.18f, 0.20f, 0.26f, 1.0f);
        drawFilledRect(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.34f, width * 0.52f, 32.0f, state.editingPassword ? inactiveColor : activeColor);
        drawFilledRect(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.44f, width * 0.52f, 32.0f, state.editingPassword ? activeColor : inactiveColor);

        // Mostra o username e a password mascarada, ou "..." se estiverem vazios.
        std::string shownUser = state.username.empty() ? std::string("...") : state.username;
        std::string shownPass = state.password.empty() ? std::string("...") : maskPassword(state.password);
        drawText(vao, vbo, ebo, shader, projection, width * 0.25f, height * 0.357f, shownUser, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), 3.0f);
        drawText(vao, vbo, ebo, shader, projection, width * 0.25f, height * 0.457f, shownPass, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), 3.0f);

        // Mostra mensagens de status, como erros ou confirmações de login/criação de conta.
        if (!state.status.empty()) {
            drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.64f, toUpperAscii(state.status), glm::vec4(0.96f, 0.82f, 0.42f, 1.0f), 3.0f);
        }
        if (state.loggedIn) {
            drawText(vao, vbo, ebo, shader, projection, width * 0.24f, height * 0.72f, "AUTENTICADO. CARREGANDO CENA...", glm::vec4(0.55f, 0.92f, 0.68f, 1.0f), 3.0f);
        }

        glEnable(GL_DEPTH_TEST);
        glfwSwapBuffers(window);
    }

    // Limpa o callback de input e o estado global antes de sair do ecrã de autenticação.
    glfwSetCharCallback(window, nullptr);
    gAuthState = nullptr;

    // Limpa os buffers de OpenGL usados para desenhar a UI.
    glDeleteBuffers(1, &ebo);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);

    // Retorna true se o login foi bem-sucedido e a aplicação deve continuar, ou false se o utilizador cancelou.
    return state.loggedIn && !glfwWindowShouldClose(window);
}
