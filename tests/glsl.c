#include "../glsl.h"
#include <stdio.h>

static int check(const char *src, const char *stage, int expected) {
  char error[128];
  int ok = zs_glsl(src, stage, *stage ? "main" : "", error, 128);
  if (ok != expected || (!ok && !error[0]) || (ok && error[0])) {
    printf("%s %s %s\n", stage, src, error);
    return 1;
  }
  return 0;
}

int main(void) {
  int failures = 0;
  failures += check("#version 300 es\n#if defined(GL_ES) && __VERSION__ == 300\n"
                    "#define COLOR(x) vec4(x)\nvoid main(){gl_Position=COLOR(1.0);}\n"
                    "#else\n#error wrong version\n#endif",
                    "vertex", 1);
  failures += check("#version 450 core\n#ifdef __ASSEMBLER__\n#error mode\n#endif\n"
                    "#define N 4\nvoid main(){int x=N;}",
                    "vertex", 1);
  failures += check("#if 0\nvoid main(){}\n#endif", "vertex", 0);
  failures += check("#error bad\nvoid main(){}", "vertex", 0);
  failures += check("#include \"bad\"\nvoid main(){}", "vertex", 0);
  failures += check(
      "#version 330\nin vec3 p; uniform mat4 m; void main(){gl_Position=m*vec4(p,1.);}",
      "vertex", 1);
  failures += check("precision mediump float; uniform sampler2D tex;in vec2 uv; out "
                    "vec4 c;void main(){c=texture(tex,uv); if(c.a<.1) discard;}",
                    "fragment", 1);
  failures += check("layout(local_size_x=8) in; layout(std430,binding=0) buffer Data "
                    "{uint values[];} data;void main(){uint i=gl_GlobalInvocationID.x; "
                    "data.values[i]+=1u;barrier();}",
                    "compute", 1);
  failures += check("struct S{vec2 a;};float f(S s){float v=0.;for(int "
                    "i=0;i<2;++i)v+=s.a[i];return v;}",
                    "", 1);
  failures +=
      check("layout(points) in;layout(points,max_vertices=1) out;void "
            "main(){gl_Position=gl_in[0].gl_Position; EmitVertex();EndPrimitive();}",
            "geometry", 1);
  failures += check("layout(vertices=3) out;void "
                    "main(){gl_out[gl_InvocationID].gl_Position=gl_in[0].gl_Position;"
                    "gl_TessLevelOuter[0]=1.;}",
                    "tess_control", 1);
  failures += check("layout(triangles) in;void "
                    "main(){gl_Position=gl_in[0].gl_Position*gl_TessCoord.x;}",
                    "tess_evaluation", 1);
  failures += check("void main();", "vertex", 0);
  failures += check("void main(float a){}", "vertex", 0);
  failures += check("void main(){gl_Position=vec3(0);}", "vertex", 0);
  failures += check("void main(){discard;}", "vertex", 0);
  failures += check("void main(){vec2 x;x.xx=vec2(0);}", "fragment", 0);
  failures += check("void main(){vec2 x;x.z=0.;}", "fragment", 0);
  failures += check("void main(){int x=1;int x;}", "compute", 0);
  failures += check("void main(){if(1)break;}", "compute", 0);
  failures += check("float f(){return false;}", "", 0);
  failures += check("float f(){return x;}", "", 0);
  failures += check("/*", "", 0);
  failures += check("void main(){vec4 p=vec4(1.,2.);}", "vertex", 0);
  failures += check("void main(){float x=1e;}", "vertex", 0);
  failures += check("void main(){float x=sin(1.,2.);}", "vertex", 0);
  failures += check("void main(){const int x=1;x++;}", "fragment", 0);
  failures += check("void main(){mat3x2 m=transpose(mat2x3(1.));}", "vertex", 1);
  failures +=
      check("void main(){mat3x2 m=outerProduct(vec2(1.),vec3(1.));}", "vertex", 1);
  failures += check("void main(){float x=determinant(mat3x2(1.));}", "vertex", 0);
  failures += check("void main(){float x=sin(true);}", "vertex", 0);
  failures +=
      check("void main(){uint x=packHalf2x16(vec2(1.));vec2 v=unpackHalf2x16(x);}",
            "vertex", 1);
  failures += check("void main(){uint x=bitfieldInsert(1u,2u,0,1);}", "vertex", 1);
  failures += check("void main(){uint x=uaddCarry(1u,2u,3u);}", "vertex", 0);
  failures +=
      check("void main(){int e;float x=frexp(1.,e);float y=ldexp(x,e);}", "vertex", 1);
  failures += check("void main(){float x=modf(1.,1.);}", "vertex", 0);
  failures += check("layout(rgba32f) uniform image2D a; void main(){vec4 "
                    "p=imageLoad(a,ivec2(0));imageStore(a,ivec2(1),p);}",
                    "compute", 1);
  failures +=
      check("uniform samplerCube s;void main(){vec4 v=textureCube(s,vec3(0.));}",
            "fragment", 1);
  failures += check("uniform sampler2D s;void main(){vec4 v=texture2D(s,vec2(0.));}",
                    "fragment", 1);
  char tiny[2];
  if (zs_glsl("\n@", "", "", tiny, 2) || tiny[0] != '2' || tiny[1]) {
    failures++;
  }
  return failures;
}
