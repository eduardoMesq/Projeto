// Fragment shader Phong da cena: combina ambiente, difusa, especular e opacidade.
#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;

// Luz direcional (tipo sol). Definida em espaço do mundo.
// Convenção: sunDirection aponta na direção em que os raios viajam (do sol para a cena).
uniform vec3 sunDirection;
uniform vec3 viewPos;
uniform vec3 lightColor;

uniform vec3 materialKa;
uniform vec3 materialKd;
uniform vec3 materialKs;
uniform float materialNs;
uniform float materialOpacity;

void main()
{
    // Normal corrigida para faces traseiras e iluminação direcional em espaço do mundo.
    vec3 norm = normalize(Normal);
    // Two-sided lighting: se a geometria estiver com winding invertido (ou forem planos),
    // iluminar o lado "de trás" invertendo a normal.
    if (!gl_FrontFacing) {
        norm = -norm;
    }
    // Para luz direcional, a direção do fragmento para a luz é o oposto da direção dos raios.
    vec3 lightDir = normalize(-sunDirection);

    // Iluminação mais ampla e menos pontual: mistura de ambiente forte,
    // luz difusa em wrap e um pequeno preenchimento hemisférico.
    float ambientStrength = 0.62;
    vec3 ambient = ambientStrength * materialKa * lightColor;

    // Difusa (Lambert)
    float wrap = 0.35;
    float ndl = dot(norm, lightDir);
    float diff = clamp((ndl + wrap) / (1.0 + wrap), 0.0, 1.0);
    vec3 diffuse = (0.52 * diff) * materialKd * lightColor;

    // Hemisférica (preenchimento de céu e chão)
    float hemiFactor = clamp(norm.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 skyColor = vec3(0.98, 0.96, 0.92);
    vec3 groundColor = vec3(0.32, 0.30, 0.28);
    vec3 hemisphere = mix(groundColor, skyColor, hemiFactor) * materialKd * 0.26;

    // Specular (Phong)
    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 reflectDir = reflect(-lightDir, norm);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), max(materialNs, 1.0));
    vec3 specular = (0.08 * spec) * materialKs * lightColor;

    // Soma das contribuições de luz antes de limitar o resultado final.
    vec3 result = ambient + diffuse + hemisphere + specular;
    // Evita saturação forte (muito comum em materiais cinzentos com specular),
    // que pode parecer "patchy" em geometrias grandes.
    result = clamp(result, vec3(0.0), vec3(1.0));
    FragColor = vec4(result, clamp(materialOpacity, 0.0, 1.0));
}
