// Vertex shader para a linha de caminho 3D desenhada por cima do edifício.
#version 330 core
layout (location = 0) in vec3 aPos;

uniform mat4 projection;
uniform mat4 view;
uniform mat4 model;

void main()
{
    // Reaproveita a matriz da cena para desenhar a rota no mesmo espaço 3D.
    gl_Position = projection * view * model * vec4(aPos, 1.0);
}
