// Fragment shader da linha de caminho 3D.
#version 330 core
out vec4 FragColor;

// Cor da linha do percurso.
uniform vec3 color;

void main()
{
    // Linha do percurso com alpha opaco para destacar o caminho no edifício.
    FragColor = vec4(color, 1.0);
}
