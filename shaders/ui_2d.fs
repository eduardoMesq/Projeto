// Fragment shader da UI 2D: pinta botões, painéis e texto com uma cor sólida.
#version 330 core
out vec4 FragColor;

// Cor sólida definida pelo código C++ para botões, painéis e texto.
uniform vec4 uiColor;

void main()
{
    // Cor sólida definida pelo código C++ para botões, painéis e texto.
    FragColor = uiColor;
}
