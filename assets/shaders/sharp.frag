#version 330 core
// Sharp pixels: integer-scaled nearest look, with a one-pixel blend only at texel borders so
// non-integer window sizes do not shimmer.
in vec2 vUV;
out vec4 color;
uniform sampler2D uTex;
uniform vec2 uSrcSize;
uniform vec2 uOutSize;

void main() {
  vec2 texel = vUV * uSrcSize;
  vec2 scale = max(floor(uOutSize / uSrcSize), vec2(1.0));
  vec2 base = floor(texel);
  vec2 dist = fract(texel) - 0.5;
  vec2 range = 0.5 - 0.5 / scale;
  vec2 f = (dist - clamp(dist, -range, range)) * scale + 0.5;
  color = vec4(texture(uTex, (base + f) / uSrcSize).rgb, 1.0);
}
