#version 450
layout(set = 0, binding = 0) uniform sampler2D atlas;
layout(constant_id = 0) const bool encodeSrgb = false;
layout(location = 0) in vec2 texcoord;
layout(location = 1) in vec4 color;
layout(location = 0) out vec4 result;

void main() {
    result = texture(atlas, texcoord) * color;
    if (encodeSrgb) {
        vec3 value = clamp(result.rgb, 0.0, 1.0);
        result.rgb = mix(1.055 * pow(value, vec3(1.0 / 2.4)) - 0.055,
                         12.92 * value, lessThanEqual(value, vec3(0.0031308)));
    }
}
