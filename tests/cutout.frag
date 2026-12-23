#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main()
{
    // Slanted bars with holes between them, like a fence
    if (fract(uv.x * 9 + uv.y * 4) < 0.5)
        discard;
    color = vec4(1);
}
