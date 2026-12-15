#version 330 core
// CRT: slight screen curvature, a scanline per source row, an RGB aperture mask and a soft vignette.
in vec2 vUV;
out vec4 color;
uniform sampler2D uTex;
uniform vec2 uSrcSize;
uniform vec2 uOutSize;

vec2 curve(vec2 uv) {
  uv = uv * 2.0 - 1.0;
  uv *= 1.0 + vec2(uv.y * uv.y, uv.x * uv.x) * vec2(0.035, 0.045);
  return uv * 0.5 + 0.5;
}

void main() {
  vec2 uv = curve(vUV);
  if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) {
    color = vec4(0.0, 0.0, 0.0, 1.0);
    return;
  }
  // Sharpen horizontally a little: sample the texel centre on x, keep y smooth for the scanline shape.
  vec2 texel = uv * uSrcSize;
  vec2 sharp = vec2((floor(texel.x) + 0.5 + clamp((fract(texel.x) - 0.5) * 2.0, -0.5, 0.5)) / uSrcSize.x, uv.y);
  vec3 c = texture(uTex, sharp).rgb;

  // Scanlines only when the picture is tall enough on screen for them to read as lines.
  float px_per_row = uOutSize.y / uSrcSize.y;
  float strength = clamp((px_per_row - 1.5) / 2.0, 0.0, 1.0) * 0.35;
  float line = 1.0 - strength * (0.5 - 0.5 * cos(fract(texel.y) * 6.2831853 + 3.14159265));
  c *= line;

  float m = mod(gl_FragCoord.x, 3.0);
  vec3 mask = vec3(m < 1.0 ? 1.0 : 0.86, (m >= 1.0 && m < 2.0) ? 1.0 : 0.86, m >= 2.0 ? 1.0 : 0.86);
  c *= mask * 1.18;

  vec2 v = uv * (1.0 - uv.yx);
  c *= clamp(pow(v.x * v.y * 18.0, 0.22), 0.0, 1.0);
  color = vec4(c, 1.0);
}
