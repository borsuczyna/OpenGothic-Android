#version 450
#extension GL_GOOGLE_include_directive : enable
#include "scene.glsl"

layout(binding=0,std140) uniform Scene { SceneDesc scene; };
layout(binding=1,std430) readonly buffer Mesh { float vertices[]; };
layout(push_constant) uniform Params { float seconds; float opacity; };
layout(location=0) out vec4 uv;
layout(location=1) out float intensity;

// G1 RenderLayer distorts each corner before rasterization and draws the mesh twice.
vec2 layerUv(vec2 base,vec3 pos,float layer) {
  float k = 0.7*layer;
  vec2 phase = vec2(pos.x+pos.z,pos.y)*(1.4*k*0.1)+0.6*k+seconds;
  return base+sin(phase)*(0.15*k)+vec2(fract(seconds*0.15),0)+layer;
  }

void main() {
  int i = gl_VertexIndex*6;
  vec3 pos = vec3(vertices[i],vertices[i+1],vertices[i+2]);
  vec2 base = vec2(vertices[i+3],vertices[i+4]);
  uv = vec4(layerUv(base,pos,1.0),layerUv(base,pos,1.5));
  intensity = vertices[i+5]*(0.5+0.5*sin(pos.x+pos.z+seconds))*opacity;
  gl_Position = scene.viewProject*vec4(pos,1);
  gl_Position.z = min(gl_Position.z,gl_Position.w);
  }
