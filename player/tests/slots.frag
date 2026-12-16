#version 450
#extension GL_GOOGLE_include_directive : require
#include "bindings.glsl"

layout(location=0) out vec4 color;
void main() {
    int i=int(gl_FragCoord.x);
    if (i<params.length()) color=params[i];
    else color=finAt((i-params.length())/front.length(),(i-params.length())%front.length());
}
