#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float revealProgress;
    float circleReveal;
    float directionCode;
    vec2 viewport;
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    float coverage;
    if (revealProgress <= 0.0) {
        coverage = 0.0;
    } else if (revealProgress >= 1.0) {
        coverage = 1.0;
    } else if (circleReveal > 0.5) {
        vec2 extent = max(viewport, vec2(1.0));
        float distance = length((qt_TexCoord0 - vec2(0.5)) * extent);
        float radius = revealProgress * length(extent) * 0.5;
        float feather = max(1.0, min(extent.x, extent.y) * 0.012);
        coverage = 1.0 - smoothstep(radius - feather, radius + feather, distance);
    } else {
        float coordinate = 1.0 - qt_TexCoord0.x;
        if (directionCode > 2.5)
            coordinate = qt_TexCoord0.y;
        else if (directionCode > 1.5)
            coordinate = 1.0 - qt_TexCoord0.y;
        else if (directionCode > 0.5)
            coordinate = qt_TexCoord0.x;
        const float feather = 0.045;
        float edge = mix(-feather, 1.0 + feather, revealProgress);
        coverage = 1.0 - smoothstep(edge - feather, edge + feather, coordinate);
    }
    fragColor = texture(source, qt_TexCoord0) * qt_Opacity * coverage;
}
