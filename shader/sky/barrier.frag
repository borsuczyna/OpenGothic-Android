#version 450
layout(binding=2) uniform sampler2D barrierMap;
layout(location=0) in vec4 uv;
layout(location=1) in float intensity;
layout(location=0) out vec4 outColor;

void main() {
  vec3 layers = texture(barrierMap,uv.xy).rgb+texture(barrierMap,uv.zw).rgb;
  outColor = vec4(layers*intensity,0);
  }
