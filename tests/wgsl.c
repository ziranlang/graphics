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
  failures +=
      check("@must_use fn a()->i32{return 1;} fn b(){_=a();_=sin(1.0);}", "", "", 1);
  failures += check("fn a()->i32{return 1;} fn b(){a();}", "", "", 1);
  failures +=
      check("var<workgroup> x:atomic<u32>; fn f(){atomicAdd(&x,1u);}", "", "", 1);
  failures += check("@must_use fn a()->i32{return 1;} fn b(){a();}", "", "", 0);
  failures += check("@must_use fn a(){}", "", "", 0);
  failures += check("@must_use @must_use fn a()->i32{return 1;}", "", "", 0);
  failures += check("fn a(){sin(1.0);}", "", "", 0);
  failures += check("fn a(){subgroupElect();}", "", "", 0);
  failures +=
      check("@group(0) @binding(0) var<storage,read> a:buffer; @compute "
            "@workgroup_size(1) fn main(){let n:u32=bufferLength(&a);let "
            "p=bufferView<u32>(&a,0u);let v=bufferArrayView<array<u32>>(&a,0u,n);}",
            "compute", "main", 1);
  failures +=
      check("var<workgroup> a:buffer<16>; fn f(){let p=bufferView<vec4f>(&a,0u);}", "",
            "", 1);
  failures += check(
      "var<workgroup> a:buffer<16>; fn f(){let p=bufferView<bool>(&a,0u);}", "", "", 0);
  failures += check(
      "var<workgroup> a:buffer<16>; fn f(){let p=bufferView<u32>(&a,-1);}", "", "", 0);
  failures +=
      check("var<workgroup> a:buffer<16>; fn f(){let p=bufferArrayView<u32>(&a,0,4);}",
            "", "", 0);
  failures += check("fn f(){var x:u32;let n=bufferLength(&x);}", "", "", 0);
  failures +=
      check("enable f16, subgroups; requires pointer_composite_access;", "", "", 1);
  failures += check("enable unknown;", "", "", 0);
  failures += check("requires unknown;", "", "", 0);
  failures += check("requires f16;", "", "", 0);
  failures += check("enable pointer_composite_access;", "", "", 0);
  failures += check("fn f(){} enable f16;", "", "", 0);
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
  failures += check("const N=2+3*4;const_assert N==14 && !false;alias "
                    "A=array<i32,N-12>;fn f(){let x=A(1,2);}",
                    "", "", 1);
  failures +=
      check("override n:u32=8;@compute @workgroup_size(n) fn "
            "main(@builtin(workgroup_id) id:vec3u){if id.x==0u {workgroupBarrier();}}",
            "compute", "main", 1);
  failures += check("@group(0) @binding(0) var<uniform> a:f32; @group(0) @binding(0) "
                    "var<uniform> b:f32; @fragment fn x(){_=a;} @fragment fn y(){_=b;}",
                    "fragment", "x", 1);
  failures += check("var<workgroup> x:atomic<u32>; @compute @workgroup_size(1) fn "
                    "f(){let old:u32=atomicAdd(&x,1u);atomicStore(&x,old);}",
                    "compute", "f", 1);
  failures += check("fn f(v:vec3f)->vec3f{return select(v,normalize(v),v>vec3f(0));}",
                    "", "", 1);
  failures += check("fn f(v:vec3f)->vec3f{return mix(v,cross(v,v),0.5);}", "", "", 1);
  failures +=
      check("fn roundtrip(x:vec4f)->vec4f{return unpack4x8unorm(pack4x8unorm(x));}", "",
            "", 1);
  const char *bad[] = {
      "fn f(){_=pack4x8unorm(vec3f());}",
      "fn f(){_=unpack2x16float(-1i);}",
      "@group(0) @binding(0) var<uniform> t:texture_2d<f32>;",
      "@group(0) @binding(0) var<uniform> a:array<u32>;",
      "@group(0) @binding(0) var<storage> x:atomic<i32>;",
      "var<workgroup> n:u32=0u;",
      "/*",
      "const_assert 2+2==5;",
      "const A=4; const_assert A<3;",
      "const_assert !(1<2);",
      "const K=1/0;",
      "const Z=3-3;alias A=array<u32,Z>;",
      "fn f(v:u32){const C=v;}",
      "fn f(){let a=true;const_assert a;}",
      "override n:u32=2; const x=n;",
      "fn g()->i32{return 1;}fn f(){const x=g();}",
      "const n=0u; @compute @workgroup_size(n) fn c(){}",
      "@group(0) @binding(0) var<uniform> a:f32; @group(0u) @binding(1-1) var<uniform> "
      "b:f32;fn get()->f32{return b;} @fragment fn f(){_=a+get();}",
      "@compute @workgroup_size(8) fn c(@builtin(local_invocation_index) id:u32){if "
      "id==0u {workgroupBarrier();}}",
      "fn sync(){storageBarrier();}@compute @workgroup_size(8) fn "
      "c(@builtin(global_invocation_id) id:vec3u){let odd=id.x%2u==1u;if odd "
      "{sync();}}",
      "@fragment fn f(@location(0) v:f32){if v>0.0{_=dpdx(v);}}",
      "fn f(){_=sin(true);}",
      "fn f(){_=sin(1u);}",
      "fn f(){_=cross(vec2f(),vec2f());}",
      "fn f(){_=dot(1.,1.);}",
      "fn f(){_=max(1u,1i);}",
      "fn f(){_=select(1,2,3);}",
      "fn f(){_=clamp(1u,2u,3i);}",
      "fn f(){_=all(vec3f());}",
      "fn f(){_=determinant(mat2x3f());}",
      "fn f(){_=arrayLength(1u);}",
      "fn f(){var a:u32;_=atomicLoad(&a);}",
      "fn f(){_=textureSample(1,2,3);}",
      "fn f(){_=countOneBits(1.);}",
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
