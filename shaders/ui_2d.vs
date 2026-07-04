// Vertex shader 2D para a interface sobreposta à cena 3D.
#version 330 core
layout (location = 0) in vec2 aPos;

uniform mat4 projection;

void main()
{
    // A UI já vem em coordenadas de ecrã, por isso basta projectá-la.
    gl_Position = projection * vec4(aPos, 0.0, 1.0);
}
