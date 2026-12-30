#include "../wgsl.h"

static int check(const char *s, const char *stage, const char *entry, int expect) {
  char msg[128];
  int ok = zs_wgsl(s, stage, entry, msg, sizeof msg);
  if (ok != expect || !!msg[0] == ok) {
    printf("FAIL %s %s %s %s\n", s, stage, entry, msg);
    return 1;
  }
  return 0;
}

int main(void) {
  int failures = 0;
  const char *shader =
      "struct V { @builtin(position) pos:vec4f, @location(0) uv:vec2f } @vertex fn "
      "vs(@builtin(vertex_index) i:u32)->V {return V(vec4f(f32(i),0,0,1),vec2f());} "
      "@fragment fn fs(v:V)->@location(0) vec4f {return shade(v.uv);} fn "
      "shade(uv:vec2f)->vec4f {return vec4f(uv,0,1);}";
  failures += check(shader, "vertex", "vs", 1);
  failures += check(shader, "fragment", "fs", 1);
  failures += check(shader, "compute", "vs", 0);
  failures += check(shader, "fragment", "shade", 0);
  failures += check(shader, "", "missing", 0);
  failures +=
      check("@group(0) @binding(0) var<storage,read_write> buf:array<u32>; @compute "
            "@workgroup_size(8,8,1) fn c(@builtin(global_invocation_id) id:vec3u){if "
            "id.x<arrayLength(&buf){buf[id.x]+=1u;} workgroupBarrier();}",
            "compute", "c", 1);
  failures += check(
      "/* /* nest */ */ enable f16; alias M=mat3x3<f32>; fn f(m:M,v:vec3f)->vec3f{var "
      "x=m*v; for(var i=0;i<3;i++){x[i]*=2.;} return x;}",
      "", "", 1);
  failures += check(
      "fn f(x:i32)->i32{switch x{case 1,2:{return 0;}default:{return x;}}}", "", "", 1);
  failures +=
      check("fn f(){var x=0u;loop{x++;continuing{break if x>=5u;}}}", "", "", 1);
  failures += check("@group(0) @binding(1) var tex:texture_2d<f32>; @group(0) "
                    "@binding(0) var s:sampler; @fragment fn f(@location(0) "
                    "uv:vec2f)->@location(0) vec4f{return textureSample(tex,s,uv);}",
                    "fragment", "f", 1);
  const char *bad[] = {"/*",
                       "fn x(){",
                       "fn x(){let a=;}",
                       "fn x(){let a=1;a=2;}",
                       "var<uniform> a:f32;",
                       "fn x()->i32{return 1u;}",
                       "fn x()->i32{if true{return 1;}}",
                       "fn x(){let a:bool=2;}",
                       "fn x(){if 1{}}",
                       "fn x(){foo();}",
                       "fn x(){x();}",
                       "fn x(){let a=vec2f().z;}",
                       "fn x(){let a=vec3f(0,1);}",
                       "fn x(){let a=1e+;}",
                       "fn x(){break;}",
                       "fn x(){return unknown;}",
                       "fn x(a:T){}",
                       "fn x(){} fn x(){}",
                       "@compute fn x(){}",
                       "@compute @workgroup_size(0) fn x(){}",
                       "@vertex fn x(){}",
                       "@fragment @vertex fn x(){}",
                       "@compute @workgroup_size(1) fn x(){discard;}",
                       "fn x(){let a=sin();}",
                       "fn a(){b();}fn b(){a();}",
                       "@compute @workgroup_size(2) fn c(){d();} fn d(){discard;}",
                       "fn x(){let a=vec4f(true);}",
                       "fn f(){let a=transpose(1);}",
                       "fn x(){let a=1+true;}",
                       "fn x(){let a=1;let a=2;}",
                       "fn x(){let a=0;}\n fn y(){_=a;}",
                       "fn x(){let a=1.0f + 1u;}"};
  for (int i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
    failures += check(bad[i], "", "", 0);
  }
  char diagnostic[80];
  if (zs_wgsl("fn f(){\n  let a = ;}", "", "", diagnostic, 80) ||
      strncmp(diagnostic, "WGSL 2:11:", 10)) {
    failures++;
  }
  char tiny[2];
  if (zs_wgsl("?", "", "", tiny, 2) || tiny[1] || zs_wgsl(NULL, NULL, NULL, NULL, 0)) {
    failures++;
  }
  return failures;
}
