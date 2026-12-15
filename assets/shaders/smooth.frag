#version 330 core
// Smooth: plain bilinear filtering.
in vec2 vUV;
out vec4 color;
uniform sampler2D uTex;

void main() {
  color = vec4(texture(uTex, vUV).rgb, 1.0);
}
