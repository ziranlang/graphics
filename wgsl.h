#ifndef ZIRAN_GRAPHICS_WGSL_H
#define ZIRAN_GRAPHICS_WGSL_H
/* Independent recursive descent implementation of https://www.w3.org/TR/WGSL/.
 * Token spans borrow source storage. Collect signatures before checking bodies
 * so helper functions can be declared after their callers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  const char *s;
  int n, kind, callee, next, divergent;
} zs_w_token;

typedef struct {
  int stage, work, position, location, builtin, group, binding, must_use;
  long long group_id, binding_id;
} zs_w_attr;

typedef struct {
  int name, type, kind, scope, first, count, body, calls, visiting, restricted;
  int constant, known, varying, seen;
  long long value;
  zs_w_attr attr;
} zs_w_symbol;

typedef struct {
  int kind, element, size, footprint;
} zs_w_composite;

typedef struct {
  const char *source;
  char *error;
  int cap, failed, i, end, depth, scope, loops, switches, fn, f16;
  zs_w_token *tokens;
  zs_w_symbol *symbols, *fields;
  zs_w_composite *types;
  int ns, nf, nt, limit, known, constant, varying, divergent;
  long long value;
} zs_w_parser;

enum {
  zs_w_bool = 1,
  zs_w_i32,
  zs_w_u32,
  zs_w_f32,
  zs_w_f16,
  zs_w_int,
  zs_w_float,
  zs_w_unknown = 9,
  zs_w_resource = 500,
  zs_w_base = 1000
};

enum {
  zs_w_var = 1,
  zs_w_const,
  zs_w_func,
  zs_w_struct,
  zs_w_alias,
  zs_w_array,
  zs_w_ptr,
  zs_w_atomic,
  zs_w_buffer
};

static int zs_w_fail(zs_w_parser *p, const char *msg) {
  if (!p->failed && p->error && p->cap > 0) {
    int line = 1, col = 1;
    const char *s = p->source;
    while (s < p->tokens[p->i].s) {
      if (*s++ == '\n') {
        line++;
        col = 1;
      } else {
        col++;
      }
    }
    snprintf(p->error, p->cap, "WGSL %d:%d: %s", line, col, msg);
  }
  p->failed = 1;
  return 0;
}

static int zs_w_digit(int c) {
  return c >= '0' && c <= '9';
}

static int zs_w_letter(int c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         (unsigned char)c >= 128;
}

static int zs_w_digits(const char *s, int hex) {
  int n = 0;
  while (zs_w_digit(s[n]) ||
         (hex && ((s[n] >= 'a' && s[n] <= 'f') || (s[n] >= 'A' && s[n] <= 'F')))) {
    n++;
  }
  return n;
}

static void zs_w_lex(zs_w_parser *p) {
  const char *s = p->source;
  while (*s) {
    zs_w_token *t = &p->tokens[p->i];
    t->s = s;
    if (*s == ' ' || (*s >= 9 && *s <= 13)) {
      s++;
      continue;
    }
    if (*s == '/' && s[1] == '/') {
      while (*s && *s != '\n' && *s != '\r') {
        s++;
      }
      continue;
    }
    if (*s == '/' && s[1] == '*') {
      int d = 1;
      s += 2;
      while (*s && d) {
        if (*s == '/' && s[1] == '*') {
          s += 2;
          d++;
        } else if (*s == '*' && s[1] == '/') {
          s += 2;
          d--;
        } else {
          s++;
        }
      }
      if (d) {
        zs_w_fail(p, "unterminated comment");
        return;
      }
      continue;
    }
    if (zs_w_letter(*s)) {
      t->kind = 10;
      while (zs_w_letter(*s) || zs_w_digit(*s)) {
        s++;
      }
    } else if (zs_w_digit(*s) || (*s == '.' && zs_w_digit(s[1]))) {
      int hex = *s == '0' && (s[1] == 'x' || s[1] == 'X');
      if (hex) {
        s += 2;
      }
      int n = zs_w_digits(s, hex);
      s += n;
      int real = *s == '.';
      if (real) {
        s++;
        int m = zs_w_digits(s, hex);
        s += m;
        n += m;
      }
      if (!n) {
        zs_w_fail(p, "invalid number");
        return;
      }
      if (*s == (hex ? 'p' : 'e') || *s == (hex ? 'P' : 'E')) {
        real = 1;
        s++;
        if (*s == '+' || *s == '-') {
          s++;
        }
        if (!zs_w_digit(*s)) {
          zs_w_fail(p, "missing exponent");
          return;
        }
        s += zs_w_digits(s, 0);
      }
      t->kind = real ? zs_w_float : zs_w_int;
      if (*s == 'f' || *s == 'h') {
        t->kind = *s++ == 'f' ? zs_w_f32 : zs_w_f16;
      } else if (!real && (*s == 'i' || *s == 'u')) {
        t->kind = *s++ == 'i' ? zs_w_i32 : zs_w_u32;
      }
      if (zs_w_letter(*s) || (!hex && n > 1 && *t->s == '0' && t->kind != zs_w_float &&
                              t->kind != zs_w_f32 && t->kind != zs_w_f16)) {
        zs_w_fail(p, "invalid numeric literal");
        return;
      }
    } else {
      char c = *s++;
      if ((*s == '=' && strchr("=!<>+-*/%&|^", c)) || (*s == c && strchr("+-&|", c)) ||
          (c == '-' && *s == '>')) {
        s++;
      }
    }
    t->n = (int)(s - t->s);
    p->i++;
  }
  p->end = p->i;
  p->tokens[p->i].s = s;
  p->i = 1;
}

static int zs_w_eq(zs_w_parser *p, int i, const char *s) {
  zs_w_token *t = &p->tokens[i];
  return t->n > 0 && (int)strlen(s) == t->n && !memcmp(t->s, s, t->n);
}

static int zs_w_same(zs_w_parser *p, int a, int b) {
  return a && b && p->tokens[a].n == p->tokens[b].n &&
         !memcmp(p->tokens[a].s, p->tokens[b].s, p->tokens[a].n);
}

static int zs_w_in(zs_w_parser *p, int i, const char *words) {
  zs_w_token *t = &p->tokens[i];
  while (*words) {
    int n = 0;
    while (words[n] && words[n] != ' ') {
      n++;
    }
    if (n == t->n && !memcmp(words, t->s, n)) {
      return 1;
    }
    words += n;
    if (*words) {
      words++;
    }
  }
  return 0;
}

static int zs_w_at(zs_w_parser *p, const char *s) {
  return zs_w_eq(p, p->i, s);
}

static int zs_w_take(zs_w_parser *p, const char *s) {
  if (p->failed || !zs_w_at(p, s)) {
    return 0;
  }
  p->i++;
  return 1;
}

static void zs_w_need(zs_w_parser *p, const char *s) {
  if (!zs_w_take(p, s)) {
    char msg[80];
    snprintf(msg, sizeof msg, "expected '%s'", s);
    zs_w_fail(p, msg);
  }
}

static int zs_w_name(zs_w_parser *p) {
  int i = p->i;
  if (p->failed || p->tokens[i].kind != 10 ||
      zs_w_in(p, i,
              "_ fn let var const override struct alias if else for while loop "
              "continuing break continue return switch case default discard true false "
              "enable requires diagnostic const_assert asm class enum typedef void") ||
      (p->tokens[i].n > 1 && p->tokens[i].s[0] == '_' && p->tokens[i].s[1] == '_')) {
    return zs_w_fail(p, "expected identifier");
  }
  p->i++;
  return i;
}

static int zs_w_lookup(zs_w_parser *p, int name) {
  for (int j = p->ns; j; j--) {
    if (zs_w_same(p, name, p->symbols[j].name)) {
      return j;
    }
  }
  return 0;
}

static int zs_w_add(zs_w_parser *p, int name, int kind, int type) {
  int j = zs_w_lookup(p, name);
  if (j && p->symbols[j].scope == p->scope) {
    return zs_w_fail(p, "duplicate declaration");
  }
  if (p->failed || p->ns >= p->limit) {
    return zs_w_fail(p, "too many declarations");
  }
  j = ++p->ns;
  zs_w_symbol *v = &p->symbols[j];
  memset(v, 0, sizeof *v);
  v->name = name;
  v->kind = kind;
  v->type = type;
  v->scope = p->scope;
  return j;
}

static int zs_w_make(zs_w_parser *p, int kind, int el, int size) {
  for (int j = 1; j <= p->nt; j++) {
    zs_w_composite *t = &p->types[j];
    if (t->kind == kind && t->element == el && t->size == size) {
      return zs_w_base + j;
    }
  }
  if (p->nt >= p->limit) {
    return zs_w_fail(p, "too many types");
  }
  zs_w_composite *t = &p->types[++p->nt];
  t->kind = kind;
  t->element = el;
  t->size = size;
  return zs_w_base + p->nt;
}

static int zs_w_fit(int dst, int src) {
  if (!dst || !src) {
    return dst == src;
  }
  if (dst == src || dst == zs_w_unknown || src == zs_w_unknown) {
    return 1;
  }
  if (dst / 10 != src / 10 || src >= 500) {
    return 0;
  }
  int a = dst % 10, b = src % 10;
  return (b == zs_w_int && a >= 2 && a <= 7) || (b == zs_w_float && (a == 4 || a == 5));
}

static int zs_w_expr(zs_w_parser *p, int min);

/* Preserve constant-expression eligibility independently of whether a scalar
 * value was folded. Override expressions are allowed only in selected contexts. */
static int zs_w_constant_expr(zs_w_parser *p, int prec, int mode) {
  int saved = p->constant;
  p->constant = mode;
  int t = zs_w_expr(p, prec);
  p->constant = saved;
  return t;
}

static void zs_w_literal(zs_w_parser *p, int i) {
  const char *s = p->tokens[i].s;
  int base = 10;
  if (*s == '0' && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    s += 2;
  }
  long long v = 0;
  while (zs_w_digit(*s) ||
         (base == 16 && ((*s >= 'a' && *s <= 'f') || (*s >= 'A' && *s <= 'F')))) {
    int d = zs_w_digit(*s) ? *s - '0' : (*s | 32) - 'a' + 10;
    if (v > 4294967295LL) {
      return;
    }
    v = v * base + d;
    s++;
  }
  p->known = 1;
  p->value = v;
}

static void zs_w_fold(zs_w_parser *p, int op, int prec, int known, long long x) {
  long long y = p->value;
  p->known = 0;
  if (!known || x < -2147483648LL || x > 2147483647LL || y < -2147483648LL ||
      y > 2147483647LL) {
    return;
  }
  if (zs_w_eq(p, op, "+")) {
    x += y;
  } else if (zs_w_eq(p, op, "-")) {
    x -= y;
  } else if (zs_w_eq(p, op, "*")) {
    x *= y;
  } else if (zs_w_in(p, op, "/ %")) {
    if (!y) {
      zs_w_fail(p, "integer division by zero");
      return;
    }
    x = zs_w_eq(p, op, "/") ? x / y : x % y;
  } else if (prec == 8) {
    if (y < 0 || y >= 32 || x < 0) {
      return;
    }
    x = zs_w_eq(p, op, "<") ? x << y : x >> y;
  } else if (zs_w_eq(p, op, "==")) {
    x = x == y;
  } else if (zs_w_eq(p, op, "!=")) {
    x = x != y;
  } else if (zs_w_eq(p, op, "<")) {
    x = x < y;
  } else if (zs_w_eq(p, op, ">")) {
    x = x > y;
  } else if (zs_w_eq(p, op, "<=")) {
    x = x <= y;
  } else if (zs_w_eq(p, op, ">=")) {
    x = x >= y;
  } else if (zs_w_eq(p, op, "&")) {
    x &= y;
  } else if (zs_w_eq(p, op, "|")) {
    x |= y;
  } else if (zs_w_eq(p, op, "^")) {
    x ^= y;
  } else if (zs_w_eq(p, op, "&&")) {
    x = x && y;
  } else if (zs_w_eq(p, op, "||")) {
    x = x || y;
  } else {
    return;
  }
  p->known = 1;
  p->value = x;
}

static int zs_w_type(zs_w_parser *p, int infer) {
  if (++p->depth > 96) {
    return zs_w_fail(p, "type nesting limit");
  }
  int i = zs_w_name(p), r = 0;
  const char *s = p->tokens[i].s;
  int n = p->tokens[i].n;
  if (zs_w_eq(p, i, "bool")) {
    r = 1;
  } else if (zs_w_eq(p, i, "i32")) {
    r = 2;
  } else if (zs_w_eq(p, i, "u32")) {
    r = 3;
  } else if (zs_w_eq(p, i, "f32")) {
    r = 4;
  } else if (zs_w_eq(p, i, "f16")) {
    r = 5;
  } else if (n >= 4 && (!memcmp(s, "vec", 3) || !memcmp(s, "mat", 3)) && s[3] >= '2' &&
             s[3] <= '4') {
    int mat = *s == 'm', k = mat ? 6 : 4, el = 0;
    if (mat && (n < 6 || s[4] != 'x' || s[5] < '2' || s[5] > '4')) {
      return zs_w_fail(p, "invalid matrix");
    }
    if (n == k + 1) {
      el = s[k] == 'f' ? 4 : s[k] == 'h' ? 5 : s[k] == 'u' ? 3 : s[k] == 'i' ? 2 : 0;
      if (!el) {
        zs_w_fail(p, "invalid type suffix");
      }
    } else if (n != k) {
      zs_w_fail(p, "invalid type");
    } else if (zs_w_take(p, "<")) {
      el = zs_w_type(p, 0);
      zs_w_take(p, ",");
      zs_w_need(p, ">");
    } else if (!infer) {
      zs_w_fail(p, "missing element type");
    }
    if (el > 5 || (mat && el && el < 4)) {
      zs_w_fail(p, "invalid element type");
    }
    r = el + (s[3] - '0') * (mat ? 100 : 10);
    if (mat) {
      r += (s[5] - '0') * 10;
    }
  } else if (zs_w_eq(p, i, "buffer")) {
    int size = 0;
    if (zs_w_take(p, "<")) {
      int count = zs_w_constant_expr(p, 9, 2);
      if ((count != zs_w_i32 && count != zs_w_u32 && count != zs_w_int) ||
          (p->known && (p->value <= 0 || p->value > 2147483647))) {
        return zs_w_fail(p, "expected positive buffer size");
      }
      size = p->known ? (int)p->value : -1;
      zs_w_take(p, ",");
      zs_w_need(p, ">");
    }
    r = zs_w_make(p, zs_w_buffer, 0, size);
  } else if (zs_w_in(p, i, "array binding_array ptr atomic")) {
    int kind = zs_w_eq(p, i, "ptr")      ? zs_w_ptr
               : zs_w_eq(p, i, "atomic") ? zs_w_atomic
                                         : zs_w_array;
    if (infer && kind == zs_w_array && !zs_w_at(p, "<")) {
      r = zs_w_make(p, kind, 0, 0);
    } else {
      zs_w_need(p, "<");
      if (kind == zs_w_ptr) {
        zs_w_name(p);
        zs_w_need(p, ",");
      }
      int el = zs_w_type(p, 0), size = 0;
      if (kind == zs_w_atomic && el != 2 && el != 3) {
        zs_w_fail(p, "atomic requires integer type");
      }
      if (zs_w_take(p, ",") && !zs_w_at(p, ">")) {
        if (kind == zs_w_array) {
          int countType = zs_w_constant_expr(p, 9, 2);
          if (countType != 2 && countType != 3 && countType != 6) {
            zs_w_fail(p, "integer array length required");
          }
          if (p->known) {
            if (p->value <= 0 || p->value > 2147483647) {
              zs_w_fail(p, "invalid array size");
            } else {
              size = (int)p->value;
            }
          }
        } else if (kind == zs_w_ptr) {
          zs_w_name(p);
        } else {
          zs_w_fail(p, "unexpected type argument");
        }
        zs_w_take(p, ",");
      }
      zs_w_need(p, ">");
      r = zs_w_make(p, kind, el, size);
    }
  } else if (zs_w_in(p, i,
                     "sampler sampler_comparison texture_external texture_depth_2d "
                     "texture_depth_2d_array texture_depth_cube "
                     "texture_depth_cube_array texture_depth_multisampled_2d")) {
    r = zs_w_eq(p, i, "sampler")              ? 500
        : zs_w_eq(p, i, "sampler_comparison") ? 501
        : zs_w_eq(p, i, "texture_external")   ? 506
                                              : 505;
  } else if (zs_w_in(
                 p, i,
                 "texture_1d texture_2d texture_2d_array texture_3d texture_cube "
                 "texture_cube_array texture_multisampled_2d texture_storage_1d "
                 "texture_storage_2d texture_storage_2d_array texture_storage_3d")) {
    zs_w_need(p, "<");
    if (n >= 16 && !memcmp(s, "texture_storage_", 16)) {
      zs_w_name(p);
      zs_w_need(p, ",");
      int access = zs_w_name(p);
      if (!zs_w_in(p, access, "read write read_write")) {
        zs_w_fail(p, "invalid texture access");
      }
      r = zs_w_eq(p, access, "write") ? 507 : zs_w_eq(p, access, "read") ? 508 : 509;
    } else {
      int el = zs_w_type(p, 0);
      if (el < 2 || el > 4) {
        zs_w_fail(p, "invalid sampled texture type");
      }
      r = 500 + el;
    }
    zs_w_need(p, ">");
  } else {
    zs_w_symbol *v = &p->symbols[zs_w_lookup(p, i)];
    if (v->kind == zs_w_struct || v->kind == zs_w_alias) {
      r = v->type;
    } else {
      zs_w_fail(p, "unknown type");
    }
  }
  if (r < 500 && r % 10 == 5 && !p->f16) {
    zs_w_fail(p, "f16 requires enable f16");
  }
  p->depth--;
  return r;
}

/* Scalar kind occupies the units digit, vector width the tens digit and
 * matrix column count the hundreds digit. Composite types are interned. */
static int zs_w_builtin(zs_w_parser *p, int i, int n, int a, int b, int c) {
  int expected = -1, r = a;
  int sync = zs_w_in(
      p, i, "workgroupBarrier storageBarrier textureBarrier workgroupUniformLoad");
  int derivative =
      zs_w_in(p, i,
              "dpdx dpdxCoarse dpdxFine dpdy dpdyCoarse dpdyFine fwidth fwidthCoarse "
              "fwidthFine textureSample textureSampleBias textureSampleCompare");
  if (sync || derivative) {
    p->symbols[p->fn].restricted |= 4 | (sync ? 1 : 2);
    if (p->divergent) {
      return zs_w_fail(p, "operation requires uniform control flow");
    }
  }
  if (p->constant &&
      (sync || derivative ||
       zs_w_in(p, i,
               "arrayLength textureDimensions textureNumLayers textureNumLevels "
               "textureNumSamples textureLoad textureStore textureSampleLevel "
               "textureSampleGrad textureGather textureGatherCompare"))) {
    return zs_w_fail(p, "runtime builtin in constant expression");
  }
  if (zs_w_in(p, i, "workgroupBarrier storageBarrier textureBarrier")) {
    expected = 0;
    r = 0;
  } else if (zs_w_in(
                 p, i,
                 "abs acos acosh asin asinh atan atanh ceil cos cosh countLeadingZeros "
                 "countOneBits countTrailingZeros degrees exp exp2 firstLeadingBit "
                 "firstTrailingBit floor fract inverseSqrt log log2 normalize "
                 "quantizeToF16 radians reverseBits round saturate sign sin sinh sqrt "
                 "tan tanh trunc transpose dpdx dpdxCoarse dpdxFine dpdy dpdyCoarse "
                 "dpdyFine fwidth fwidthCoarse fwidthFine workgroupUniformLoad "
                 "subgroupAdd subgroupMul subgroupMin subgroupMax subgroupAnd "
                 "subgroupOr subgroupXor subgroupExclusiveAdd subgroupExclusiveMul "
                 "subgroupInclusiveAdd subgroupInclusiveMul subgroupBroadcastFirst "
                 "quadSwapX quadSwapY quadSwapDiagonal")) {
    expected = 1;
    if (zs_w_eq(p, i, "transpose")) {
      if (a < 100 || a >= 500) {
        return zs_w_fail(p, "expected matrix");
      }
      r = a / 100 * 10 + a / 10 % 10 * 100 + a % 10;
    }

  } else if (zs_w_in(p, i, "all any subgroupAll subgroupAny subgroupElect")) {
    expected = zs_w_eq(p, i, "subgroupElect") ? 0 : 1;
    r = 1;
  } else if (zs_w_in(p, i, "length determinant")) {
    expected = 1;
    r = a % 10;
  } else if (zs_w_in(p, i, "dot distance dot4I8Packed dot4U8Packed")) {
    expected = 2;
    r = zs_w_eq(p, i, "dot4I8Packed") ? 2 : a % 10;
  } else if (zs_w_in(p, i,
                     "atan2 cross ldexp max min pow reflect step subgroupBroadcast "
                     "subgroupShuffle subgroupShuffleXor subgroupShuffleUp "
                     "subgroupShuffleDown quadBroadcast")) {
    expected = 2;
    if (zs_w_eq(p, i, "step") || zs_w_fit(b, a)) {
      r = b;
    }
  } else if (zs_w_in(
                 p, i,
                 "clamp extractBits faceForward fma mix refract select smoothstep")) {
    expected = 3;
    if (zs_w_eq(p, i, "smoothstep")) {
      r = 9;
    }
    if (zs_w_eq(p, i, "select") && zs_w_fit(b, a)) {
      r = b;
    }
  } else if (zs_w_eq(p, i, "insertBits")) {
    expected = 4;
  } else if (zs_w_in(p, i,
                     "arrayLength textureNumLayers textureNumLevels textureNumSamples "
                     "pack4x8snorm pack4x8unorm pack4xI8 pack4xU8 pack4xI8Clamp "
                     "pack4xU8Clamp pack2x16snorm pack2x16unorm pack2x16float")) {
    expected = 1;
    r = 3;
  } else if (zs_w_in(
                 p, i,
                 "frexp modf unpack4x8snorm unpack4x8unorm unpack4xI8 unpack4xU8 "
                 "unpack2x16snorm unpack2x16unorm unpack2x16float subgroupBallot")) {
    expected = 1;
    r = 9;
  } else if (zs_w_in(p, i,
                     "atomicLoad atomicStore atomicAdd atomicSub atomicMax atomicMin "
                     "atomicAnd atomicOr atomicXor atomicExchange "
                     "atomicCompareExchangeWeak")) {
    expected = zs_w_eq(p, i, "atomicLoad")                  ? 1
               : zs_w_eq(p, i, "atomicCompareExchangeWeak") ? 3
                                                            : 2;
    if (a <= 1000 || p->types[a - 1000].kind != zs_w_ptr) {
      return zs_w_fail(p, "expected atomic pointer");
    }
    int atom = p->types[a - 1000].element;
    if (atom <= 1000 || p->types[atom - 1000].kind != zs_w_atomic) {
      return zs_w_fail(p, "expected atomic pointer");
    }
    int scalar = p->types[atom - 1000].element;
    if ((n >= 2 && !zs_w_fit(scalar, b)) || (n >= 3 && !zs_w_fit(scalar, c))) {
      return zs_w_fail(p, "wrong atomic operand");
    }
    r = expected == 3 ? 9 : zs_w_eq(p, i, "atomicStore") ? 0 : scalar;
  } else if (zs_w_in(p, i,
                     "textureDimensions textureGather textureGatherCompare textureLoad "
                     "textureSample textureSampleBias textureSampleCompare "
                     "textureSampleCompareLevel textureSampleGrad textureSampleLevel "
                     "textureSampleBaseClampToEdge textureStore")) {
    if (n < (zs_w_eq(p, i, "textureDimensions") ? 1
             : zs_w_eq(p, i, "textureLoad")     ? 2
                                                : 3)) {
      zs_w_fail(p, "missing texture arguments");
    }
    int tex = zs_w_eq(p, i, "textureGather") && a < 500 ? b : a;
    if (tex < 502 || tex > 509) {
      return zs_w_fail(p, "expected texture");
    }
    if (zs_w_eq(p, i, "textureStore")) {
      if (tex != 507 && tex != 509) {
        return zs_w_fail(p, "expected writable storage texture");
      }
      r = 0;
    } else if (zs_w_eq(p, i, "textureDimensions")) {
      if (n > 2) {
        return zs_w_fail(p, "invalid textureDimensions arguments");
      }
      r = 9;
    } else if (zs_w_eq(p, i, "textureLoad")) {
      if (tex == 507) {
        return zs_w_fail(p, "write-only texture");
      }
      r = tex == 505 ? 4 : tex <= 504 ? 40 + tex - 500 : 9;
    } else if (zs_w_in(p, i, "textureGather textureGatherCompare")) {
      r = tex <= 504 ? 40 + tex - 500 : 44;
    } else {
      int compare = zs_w_in(p, i, "textureSampleCompare textureSampleCompareLevel");
      if (b != (compare ? 501 : 500) || (compare && tex != 505) || tex < 504 ||
          tex > 506) {
        return zs_w_fail(p, "incompatible texture or sampler");
      }
      r = tex == 505 ? 4 : 44;
    }
  } else {
    return zs_w_fail(p, "unknown function");
  }
  if (expected >= 0 && expected != n) {
    zs_w_fail(p, "wrong builtin argument count");
  }
  if (zs_w_in(p, i, "textureNumLayers textureNumLevels textureNumSamples") &&
      (a < 502 || a > 509)) {
    return zs_w_fail(p, "texture query requires texture");
  }
  if (zs_w_eq(p, i, "workgroupUniformLoad")) {
    if (a <= 1000 || p->types[a - 1000].kind != zs_w_ptr) {
      return zs_w_fail(p, "workgroupUniformLoad requires pointer");
    }
    r = p->types[a - 1000].element;
  }
  if (zs_w_in(p, i,
              "unpack4x8snorm unpack4x8unorm unpack4xI8 unpack4xU8 unpack2x16snorm "
              "unpack2x16unorm unpack2x16float")) {
    if (!zs_w_fit(3, a)) {
      return zs_w_fail(p, "unpack requires u32");
    }
    r = zs_w_eq(p, i, "unpack4xI8")                      ? 42
        : zs_w_eq(p, i, "unpack4xU8")                    ? 43
        : zs_w_in(p, i, "unpack4x8snorm unpack4x8unorm") ? 44
                                                         : 24;
  }
  if (zs_w_in(p, i,
              "pack4x8snorm pack4x8unorm pack4xI8 pack4xU8 pack4xI8Clamp pack4xU8Clamp "
              "pack2x16snorm pack2x16unorm pack2x16float")) {
    int want = zs_w_in(p, i, "pack4xI8 pack4xI8Clamp")      ? 42
               : zs_w_in(p, i, "pack4xU8 pack4xU8Clamp")    ? 43
               : zs_w_in(p, i, "pack4x8snorm pack4x8unorm") ? 44
                                                            : 24;
    if (!zs_w_fit(want, a)) {
      return zs_w_fail(p, "incorrect pack vector type");
    }
  }
  if (zs_w_eq(p, i, "arrayLength")) {
    if (a <= 1000 || p->types[a - 1000].kind != zs_w_ptr) {
      return zs_w_fail(p, "arrayLength requires a pointer");
    }
    int el = p->types[a - 1000].element;
    if (el <= 1000 || p->types[el - 1000].kind != zs_w_array ||
        p->types[el - 1000].size) {
      return zs_w_fail(p, "expected runtime array");
    }
  }
  if (zs_w_in(p, i, "all any subgroupAll subgroupAny") && a != 9 &&
      (a >= 100 || a % 10 != 1)) {
    return zs_w_fail(p, "expected boolean argument");
  }
  if (zs_w_eq(p, i, "determinant") && (a < 100 || a >= 500 || a / 100 != a / 10 % 10)) {
    return zs_w_fail(p, "expected square matrix");
  }
  if (zs_w_in(p, i, "abs sign min max clamp dot") && a != 9 &&
      (a >= 100 || a % 10 == 1)) {
    return zs_w_fail(p, "expected numeric argument");
  }
  if (zs_w_in(p, i,
              "countLeadingZeros countTrailingZeros countOneBits firstLeadingBit "
              "firstTrailingBit reverseBits extractBits insertBits") &&
      a != 9 && (a >= 100 || (a % 10 != 2 && a % 10 != 3 && a % 10 != 6))) {
    return zs_w_fail(p, "expected integer argument");
  }
  if (zs_w_in(p, i,
              "acos acosh asin asinh atan atanh atan2 ceil cos cosh degrees exp exp2 "
              "floor fract inverseSqrt log log2 normalize quantizeToF16 radians round "
              "saturate sin sinh sqrt tan tanh trunc length distance cross pow mix "
              "smoothstep step reflect refract fma faceForward dpdx dpdy fwidth") &&
      a != 9) {
    if (a >= 100 || a % 10 < 4) {
      return zs_w_fail(p, "expected floating point argument");
    }
    if (n > 1 && b != 9 && (b >= 100 || b % 10 < 4)) {
      return zs_w_fail(p, "expected floating point argument");
    }
    if (r % 10 == 6) {
      r++;
    }
  }
  if (zs_w_in(p, i, "dot normalize reflect refract faceForward") && a != 9 && a < 20) {
    return zs_w_fail(p, "expected vector");
  }
  if (zs_w_eq(p, i, "cross") && a != 9 && a / 10 != 3) {
    return zs_w_fail(p, "expected vec3");
  }
  if (zs_w_in(p, i,
              "min max clamp mix cross dot reflect refract select atan2 step pow "
              "smoothstep distance fma faceForward")) {
    if (!zs_w_fit(a, b) && !zs_w_fit(b, a)) {
      return zs_w_fail(p, "incompatible builtin arguments");
    }
    int common = zs_w_fit(a, b) ? a : b;
    if (zs_w_eq(p, i, "select")) {
      if (c != 9 && c != 1 && c != common / 10 * 10 + 1) {
        return zs_w_fail(p, "invalid select condition");
      }
    } else if (n == 3 && c != 9) {
      int target = zs_w_eq(p, i, "refract") || (zs_w_eq(p, i, "mix") && c < 10)
                       ? common % 10
                       : common;
      if (!zs_w_fit(target, c) && !zs_w_fit(c, target)) {
        return zs_w_fail(p, "incompatible third argument");
      }
      if (zs_w_eq(p, i, "smoothstep")) {
        r = zs_w_fit(c, common) ? c : common;
        if (r % 10 == 6) {
          r++;
        }
      }
    }
  }
  return r;
}

/* A view may contain only host-shareable values. Classify a runtime-sized
 * array (including a structure's final member) separately from fixed data. */
static int zs_w_footprint(zs_w_parser *p, int type, int depth) {
  if (depth > 96) {
    return 0;
  }
  if (type <= zs_w_base) {
    return type > 0 && type < zs_w_resource && type % 10 != zs_w_bool;
  }
  zs_w_composite *t = &p->types[type - zs_w_base];
  if (t->kind == zs_w_array) {
    if (zs_w_footprint(p, t->element, depth + 1) != 1) {
      return 0;
    }
    return t->size ? 1 : 2;
  }
  if (t->kind != zs_w_struct) {
    return 0;
  }
  /* A struct may reuse the same nested type in many fields. */
  if (t->footprint) {
    return t->footprint;
  }
  zs_w_symbol *v = &p->symbols[t->element];
  int result = 1;
  for (int j = 0; j < v->count; ++j) {
    if (result != 1) {
      return 0;
    }
    result = zs_w_footprint(p, p->fields[v->first + j].type, depth + 1);
  }
  t->footprint = result;
  return result;
}

static int zs_w_buffer_call(zs_w_parser *p, int name) {
  int length = zs_w_eq(p, name, "bufferLength");
  int array = zs_w_eq(p, name, "bufferArrayView");
  int type = 0;
  if (!length) {
    zs_w_need(p, "<");
    type = zs_w_type(p, 0);
    zs_w_need(p, ">");
    int footprint = zs_w_footprint(p, type, 0);
    if (!footprint || (array && footprint != 2)) {
      return zs_w_fail(p, "invalid buffer view store type");
    }
  }
  zs_w_need(p, "(");
  int ptr = zs_w_expr(p, 1);
  if (ptr <= zs_w_base || p->types[ptr - zs_w_base].kind != zs_w_ptr) {
    return zs_w_fail(p, "expected buffer pointer");
  }
  int el = p->types[ptr - zs_w_base].element;
  if (el <= zs_w_base || p->types[el - zs_w_base].kind != zs_w_buffer) {
    return zs_w_fail(p, "expected buffer pointer");
  }
  for (int k = 0; k < (length ? 0 : array ? 2 : 1); ++k) {
    zs_w_need(p, ",");
    int arg = zs_w_expr(p, 1);
    if ((arg != zs_w_i32 && arg != zs_w_u32 && arg != zs_w_int) ||
        (p->known && p->value < 0)) {
      return zs_w_fail(p, "expected nonnegative byte count");
    }
  }
  zs_w_take(p, ",");
  zs_w_need(p, ")");
  p->known = 0;
  return length ? zs_w_u32 : zs_w_make(p, zs_w_ptr, type, 0);
}

static int zs_w_call(zs_w_parser *p, int i, int type, int fn) {
  zs_w_symbol *v = &p->symbols[fn];
  int n = 0, a = 0, b = 0, c = 0, width = 0;
  zs_w_need(p, "(");
  while (!p->failed && !zs_w_at(p, ")")) {
    int t = zs_w_expr(p, 1);
    if (!t) {
      zs_w_fail(p, "void argument");
    }
    if (!n) {
      a = t;
    }
    if (n == 2) {
      c = t;
    }
    if (n == 1) {
      b = t;
    }
    if (type >= 20 && type < 50 && type % 10 && t != 9 &&
        (t >= 100 || ((t % 10 == 1) != (type % 10 == 1)))) {
      zs_w_fail(p, "invalid vector element");
    }
    if (t == 9) {
      width = -1000000;
    } else {
      width += t >= 10 && t < 100 ? t / 10 : 1;
    }
    if (fn && (n >= v->count || !zs_w_fit(p->fields[v->first + n].type, t))) {
      zs_w_fail(p, "invalid argument");
    }
    if (type > 1000) {
      zs_w_composite *c = &p->types[type - 1000];
      if (c->kind == zs_w_array && c->element && !zs_w_fit(c->element, t)) {
        zs_w_fail(p, "array element mismatch");
      }
    }
    n++;
    if (!zs_w_take(p, ",")) {
      break;
    }
  }
  zs_w_need(p, ")");
  if (!type || type > 3 || n != 1) {
    p->known = 0;
  }
  if (fn) {
    if (n != v->count && (!type || n)) {
      zs_w_fail(p, "wrong argument count");
    }
    if (!type) {
      p->tokens[i].divergent = p->divergent;
      p->tokens[i].callee = fn;
      p->tokens[i].next = p->symbols[p->fn].calls;
      p->symbols[p->fn].calls = i;
    }
    if (!type && (p->constant || !p->fn || fn == p->fn || v->attr.stage)) {
      zs_w_fail(p, "invalid function call");
    }
    return v->type;
  }
  if (zs_w_eq(p, i, "bitcast")) {
    if (n != 1) {
      zs_w_fail(p, "expected one bitcast argument");
    }
    return type;
  }
  if (!type) {
    return zs_w_builtin(p, i, n, a, b, c);
  }
  if (type < 10 && a >= 10) {
    zs_w_fail(p, "expected scalar argument");
  }
  if (type < 10 && n > 1) {
    zs_w_fail(p, "invalid scalar constructor");
  }
  if (type >= 10 && type < 100 && n && width >= 0 && width != type / 10 &&
      !(n == 1 && a < 10)) {
    zs_w_fail(p, "wrong vector width");
  }
  if (type < 500 && type % 10 == 0) {
    if (!n) {
      zs_w_fail(p, "cannot infer component type");
    }
    if (a == 9) {
      return 9;
    }
    type += a % 10;
  }
  if (type > 1000) {
    zs_w_composite *c = &p->types[type - 1000];
    if (c->kind == zs_w_array) {
      if (n && c->size && c->size != n) {
        zs_w_fail(p, "wrong array length");
      }
      if (!c->size) {
        type = zs_w_make(p, zs_w_array, c->element ? c->element : a, n);
      }
    }
  }
  return type;
}

static int zs_w_primary(zs_w_parser *p) {
  int i = p->i, t = p->tokens[i].kind;
  p->known = 0;
  if (t > 0 && t < 10) {
    if (t == 2 || t == 3 || t == 6) {
      zs_w_literal(p, i);
    }
    if (t == 5 && !p->f16) {
      zs_w_fail(p, "f16 requires enable f16");
    }
    p->i++;
  } else if (zs_w_take(p, "true") || zs_w_take(p, "false")) {
    t = 1;
    p->known = 1;
    p->value = zs_w_eq(p, i, "true");
  } else if (zs_w_take(p, "(")) {
    t = zs_w_expr(p, 1);
    zs_w_need(p, ")");
  } else if (zs_w_in(p, i, "! - ~ * &")) {
    p->i++;
    t = zs_w_expr(p, 12);
    if (p->known) {
      if (zs_w_eq(p, i, "-")) {
        p->value = -p->value;
      } else if (zs_w_eq(p, i, "!")) {
        p->value = !p->value;
      } else if (zs_w_eq(p, i, "~")) {
        p->value = ~p->value;
      } else {
        p->known = 0;
      }
    }
    if (zs_w_eq(p, i, "!") && t != 9 && t % 10 != 1) {
      zs_w_fail(p, "expected boolean");
    }
    if (zs_w_eq(p, i, "&")) {
      t = zs_w_make(p, zs_w_ptr, t, 0);
    }
    if (zs_w_eq(p, i, "*")) {
      if (t <= 1000 || p->types[t - 1000].kind != zs_w_ptr) {
        return zs_w_fail(p, "expected pointer");
      }
      t = p->types[t - 1000].element;
    }
  } else {
    int j = zs_w_lookup(p, i);
    zs_w_symbol *v = &p->symbols[j];
    const char *s = p->tokens[i].s;
    if (!j && zs_w_in(p, i, "bufferView bufferArrayView bufferLength")) {
      p->i++;
      t = zs_w_buffer_call(p, i);
    } else if (zs_w_take(p, "bitcast")) {
      zs_w_need(p, "<");
      t = zs_w_type(p, 0);
      zs_w_need(p, ">");
      t = zs_w_call(p, i, t, 0);
    } else if (v->kind == zs_w_struct || v->kind == zs_w_alias ||
               (!j && (zs_w_in(p, i, "bool i32 u32 f32 f16 array") ||
                       (p->tokens[i].n >= 4 &&
                        (!memcmp(s, "vec", 3) || !memcmp(s, "mat", 3)) &&
                        zs_w_digit(s[3]))))) {
      t = zs_w_type(p, 1);
      t = zs_w_call(p, i, t, v->kind == zs_w_struct ? j : 0);
    } else {
      zs_w_name(p);
      if (zs_w_at(p, "(")) {
        if (j && v->kind != zs_w_func) {
          return zs_w_fail(p, "value is not callable");
        }
        t = zs_w_call(p, i, 0, j);
      } else {
        if (!j || v->kind == zs_w_func) {
          return zs_w_fail(p, "unknown value");
        }
        t = v->type;
        if (p->constant && (!v->constant || v->constant > p->constant)) {
          zs_w_fail(p, "expected constant expression");
        }
        p->known = v->known;
        p->value = v->value;
        p->varying += v->varying;
        if (v->attr.binding && p->fn) {
          p->tokens[i].callee = j;
          p->tokens[i].next = p->symbols[p->fn].calls;
          p->symbols[p->fn].calls = i;
        }
      }
    }
  }
  while (!p->failed) {
    if (zs_w_take(p, "[")) {
      int index = zs_w_expr(p, 1);
      if (index != 2 && index != 3 && index != 6 && index != 9) {
        zs_w_fail(p, "integer index required");
      }
      zs_w_need(p, "]");
      p->known = 0;
      if (t > 1000 && p->types[t - 1000].kind == zs_w_array) {
        t = p->types[t - 1000].element;
      } else if (t >= 10 && t < 500) {
        t = t % 100 < 50 && t >= 100 ? t % 100 : t % 10;
      } else if (t != 9) {
        zs_w_fail(p, "not indexable");
      }
    } else if (zs_w_take(p, ".")) {
      int m = zs_w_name(p);
      if (t == 9) {
        continue;
      }
      if (t > 1000 && p->types[t - 1000].kind == zs_w_struct) {
        zs_w_symbol *v = &p->symbols[p->types[t - 1000].element];
        t = 0;
        for (int k = 0; k < v->count; k++) {
          zs_w_symbol *f = &p->fields[v->first + k];
          if (zs_w_same(p, f->name, m)) {
            t = f->type;
          }
        }
        if (!t) {
          zs_w_fail(p, "unknown member");
        }
      } else if (t >= 20 && t < 50) {
        zs_w_token *x = &p->tokens[m];
        const char *set = strchr("xyzw", x->s[0]) ? "xyzw" : "rgba";
        if (x->n > 4) {
          zs_w_fail(p, "invalid swizzle");
        }
        for (int k = 0; k < x->n; k++) {
          const char *q = strchr(set, x->s[k]);
          if (!q || q - set >= t / 10) {
            zs_w_fail(p, "invalid swizzle");
          }
        }
        t = t % 10 + (x->n == 1 ? 0 : x->n * 10);
      } else {
        zs_w_fail(p, "member requires vector or struct");
      }
    } else {
      break;
    }
  }
  return t;
}

static int zs_w_prec(zs_w_parser *p) {
  int i = p->i;
  if (zs_w_at(p, "||")) {
    return 1;
  }
  if (zs_w_at(p, "&&")) {
    return 2;
  }
  if (zs_w_at(p, "|")) {
    return 3;
  }
  if (zs_w_at(p, "^")) {
    return 4;
  }
  if (zs_w_at(p, "&")) {
    return 5;
  }
  if (zs_w_in(p, i, "== !=")) {
    return 6;
  }
  if (zs_w_in(p, i, "< > <= >=")) {
    if (zs_w_same(p, i, i + 1) && p->tokens[i].s + 1 == p->tokens[i + 1].s) {
      return 8;
    }
    return 7;
  }
  if (zs_w_in(p, i, "+ -")) {
    return 9;
  }
  if (zs_w_in(p, i, "* / %")) {
    return 10;
  }
  return 0;
}

static int zs_w_expr(zs_w_parser *p, int min) {
  if (p->failed) {
    return 0;
  }
  if (++p->depth > 96) {
    return zs_w_fail(p, "expression nesting limit");
  }
  int a = zs_w_primary(p);
  while (!p->failed) {
    int prec = zs_w_prec(p);
    if (prec < min) {
      break;
    }
    int op = p->i;
    p->i += prec == 8 ? 2 : 1;
    int known = p->known;
    long long value = p->value;
    int b = zs_w_expr(p, prec + 1);
    zs_w_fold(p, op, prec, known && p->known, value);
    if (!a || !b) {
      return zs_w_fail(p, "void operand");
    }
    if (a == 9 || b == 9) {
      a = 9;
      continue;
    }
    if (prec <= 2) {
      if (a != 1 || b != 1) {
        zs_w_fail(p, "logical operands must be bool");
      }
    } else if (prec == 8) {
      if (b % 10 != 3 && b % 10 != 6) {
        zs_w_fail(p, "invalid shift count");
      }
    } else {
      if (a >= 500 || b >= 500) {
        return zs_w_fail(p, "invalid composite operands");
      }
      if (prec >= 9 && (a % 10 == 1 || b % 10 == 1)) {
        zs_w_fail(p, "boolean arithmetic");
      }
      if (prec >= 9 && a < 500 && b < 500 && a / 10 != b / 10) {
        if (a < 10) {
          a += b / 10 * 10;
        } else if (b < 10) {
          b += a / 10 * 10;
        } else if (zs_w_eq(p, op, "*") && (a >= 100 || b >= 100)) {
          if (a >= 100 && b >= 100) {
            a = b / 100 * 100 + a % 100;
          } else {
            a = a >= 100 ? a % 100 : b / 100 * 10 + b % 10;
          }
          continue;
        }
      }
      if (zs_w_fit(b, a)) {
        a = b;
      } else if (!zs_w_fit(a, b)) {
        zs_w_fail(p, "incompatible operands");
      }
      if (prec == 6 || prec == 7) {
        a = a / 10 * 10 + 1;
      }
    }
  }
  p->depth--;
  return a;
}

static void zs_w_attrs(zs_w_parser *p, zs_w_attr *a) {
  memset(a, 0, sizeof *a);
  while (zs_w_take(p, "@")) {
    int i = zs_w_name(p);
    if (zs_w_in(p, i, "vertex fragment compute")) {
      if (a->stage) {
        zs_w_fail(p, "multiple stages");
      }
      a->stage = zs_w_eq(p, i, "vertex") ? 1 : zs_w_eq(p, i, "fragment") ? 2 : 3;
      continue;
    }
    if (zs_w_eq(p, i, "must_use")) {
      if (a->must_use++) {
        zs_w_fail(p, "duplicate must_use attribute");
      }
      continue;
    }
    if (zs_w_eq(p, i, "invariant")) {
      continue;
    }
    zs_w_need(p, "(");
    int arg = p->i;
    if (zs_w_eq(p, i, "builtin")) {
      if (a->builtin || a->location) {
        zs_w_fail(p, "duplicate IO attribute");
      }
      a->builtin = zs_w_name(p);
      a->position = zs_w_eq(p, arg, "position");
      if (!zs_w_in(p, arg,
                   "position vertex_index instance_index front_facing frag_depth "
                   "sample_index sample_mask local_invocation_id "
                   "local_invocation_index global_invocation_id workgroup_id "
                   "num_workgroups subgroup_invocation_id subgroup_size clip_distances "
                   "primitive_index subgroup_id num_subgroups")) {
        zs_w_fail(p, "unknown builtin");
      }
    } else if (zs_w_in(p, i, "interpolate diagnostic")) {
      zs_w_name(p);
      if (zs_w_take(p, ",")) {
        zs_w_name(p);
        if (zs_w_take(p, ".")) {
          zs_w_name(p);
        }
      }
    } else if (zs_w_in(
                   p, i,
                   "workgroup_size location group binding align size id blend_src")) {
      int work = zs_w_eq(p, i, "workgroup_size");
      if (work) {
        if (a->work) {
          zs_w_fail(p, "duplicate workgroup size");
        }
        a->work = 1;
      }
      if (zs_w_eq(p, i, "location")) {
        if (a->location || a->builtin) {
          zs_w_fail(p, "duplicate IO attribute");
        }
        a->location = arg;
      }
      if (zs_w_eq(p, i, "group")) {
        if (a->group) {
          zs_w_fail(p, "duplicate group");
        }
        a->group = arg;
      }
      if (zs_w_eq(p, i, "binding")) {
        if (a->binding) {
          zs_w_fail(p, "duplicate binding");
        }
        a->binding = arg;
      }
      int count = 0;
      do {
        if (++count > (work ? 3 : 1) || zs_w_at(p, "-") ||
            (work && zs_w_in(p, p->i, "0 0u 0i"))) {
          zs_w_fail(p, "invalid attribute argument");
        }
        int t = zs_w_constant_expr(p, 1, work ? 2 : 1);
        if (p->known && (p->value < 0 || (work && !p->value))) {
          zs_w_fail(p, "invalid attribute value");
        }
        if (zs_w_eq(p, i, "group")) {
          a->group_id = p->known ? p->value : -arg;
        }
        if (zs_w_eq(p, i, "binding")) {
          a->binding_id = p->known ? p->value : -arg;
        }
        if (t != 2 && t != 3 && t != 6) {
          zs_w_fail(p, "expected integer attribute");
        }
      } while (zs_w_take(p, ",") && !zs_w_at(p, ")"));
    } else {
      zs_w_fail(p, "unknown attribute");
    }
    zs_w_take(p, ",");
    zs_w_need(p, ")");
  }
}

static void zs_w_decl(zs_w_parser *p, zs_w_attr *a) {
  int start = p->i;
  int var = zs_w_take(p, "var"), resource = 0, mutable = var, space = 0;
  if (!var) {
    if (!zs_w_take(p, "const") && !zs_w_take(p, p->scope ? "let" : "override")) {
      zs_w_fail(p, "expected declaration");
      return;
    }
  }
  if (var && zs_w_take(p, "<")) {
    space = zs_w_name(p);
    if (!zs_w_in(p, space,
                 p->scope ? "function"
                          : "private workgroup storage uniform push_constant")) {
      zs_w_fail(p, "invalid address space");
    }
    resource = zs_w_in(p, space, "uniform storage");
    if (resource) {
      mutable = 0;
    }
    if (zs_w_take(p, ",")) {
      if (!zs_w_eq(p, space, "storage") || !zs_w_in(p, p->i, "read read_write")) {
        zs_w_fail(p, "invalid access mode");
      }
      mutable = zs_w_take(p, "read_write");
      if (!mutable) {
        zs_w_need(p, "read");
      }
    }
    zs_w_need(p, ">");
  }
  int name = zs_w_name(p), type = 0;
  if (zs_w_take(p, ":")) {
    type = zs_w_type(p, 0);
  }
  int varying = p->varying;
  int constant = zs_w_eq(p, start, "const") ? 1 : zs_w_eq(p, start, "override") ? 2 : 0;
  int init = zs_w_take(p, "=");
  if (init) {
    int t = zs_w_constant_expr(p, 1, constant ? constant : p->scope ? 0 : 2);
    if (!t || (type && !zs_w_fit(type, t)) || resource) {
      zs_w_fail(p, "invalid initializer");
    }
    if (!type) {
      type = t;
      if (var || zs_w_eq(p, start, "let")) {
        if (t < 500 && t % 10 == 6) {
          type -= 4;
        }
        if (t < 500 && t % 10 == 7) {
          type -= 3;
        }
      }
    }
  } else if (!type || (!var && !zs_w_eq(p, start, "override"))) {
    zs_w_fail(p, "missing initializer or type");
  }
  if (type >= 500 && type < 1000) {
    if (space) {
      zs_w_fail(p, "texture or sampler must omit address space");
    }
    mutable = 0;
    resource = 1;
  }
  if (resource && type < 500 && type % 10 == 1) {
    zs_w_fail(p, "boolean buffer type is not host-shareable");
  }
  if (type > 1000) {
    zs_w_composite *t = &p->types[type - 1000];
    if (t->kind == zs_w_buffer && (!zs_w_in(p, space, "storage uniform workgroup") ||
                                   (!t->size && !zs_w_eq(p, space, "storage")))) {
      zs_w_fail(p, "invalid buffer address space");
    }
    if (t->kind == zs_w_atomic &&
        (!zs_w_in(p, space, "storage workgroup") || !mutable)) {
      zs_w_fail(p, "atomic requires writable storage or workgroup memory");
    }
    if (t->kind == zs_w_array && !t->size && zs_w_eq(p, space, "uniform")) {
      zs_w_fail(p, "runtime array requires storage address space");
    }
  }
  if (init && zs_w_eq(p, space, "workgroup")) {
    zs_w_fail(p, "workgroup variable cannot have an initializer");
  }
  if (resource != !!a->group || resource != !!a->binding) {
    zs_w_fail(p, resource ? "resource requires group and binding"
                          : "binding attributes require a resource");
  }
  if (resource && (init || !var || p->scope)) {
    zs_w_fail(p, "invalid resource declaration");
  }
  int j = zs_w_add(p, name, mutable ? zs_w_var : zs_w_const, type);
  p->symbols[j].attr = *a;
  p->symbols[j].constant = constant;
  p->symbols[j].known = constant == 1 && p->known;
  p->symbols[j].value = p->value;
  p->symbols[j].varying = p->varying != varying || (!p->scope && mutable);
}

static void zs_w_cond(zs_w_parser *p) {
  int t = zs_w_expr(p, 1);
  if (t != 1 && t != 9) {
    zs_w_fail(p, "expected boolean condition");
  }
}

static void zs_w_simple(zs_w_parser *p) {
  if (zs_w_in(p, p->i, "let const var")) {
    zs_w_attr a;
    memset(&a, 0, sizeof a);
    zs_w_decl(p, &a);
    return;
  }
  if (zs_w_take(p, "_")) {
    zs_w_need(p, "=");
    if (!zs_w_expr(p, 1)) {
      zs_w_fail(p, "void assignment");
    }
    return;
  }
  int i = p->i, j = zs_w_lookup(p, i), t = zs_w_expr(p, 11);
  if (p->failed) {
    return;
  }
  if (zs_w_in(p, p->i, "= += -= *= /= %= &= |= ^= ++ --") ||
      (zs_w_at(p, "<") && zs_w_eq(p, p->i + 1, "<=")) ||
      (zs_w_at(p, ">") && zs_w_eq(p, p->i + 1, ">="))) {
    if (p->symbols[j].kind != zs_w_var && !zs_w_in(p, i, "* (")) {
      zs_w_fail(p, "assignment requires writable variable");
    }
    if (zs_w_take(p, "++") || zs_w_take(p, "--")) {
      if (t != 2 && t != 3 && t != 9) {
        zs_w_fail(p, "expected integer variable");
      }
      return;
    }
    int op = p->i;
    if (!p->failed) {
      p->i += zs_w_in(p, op, "< >") ? 2 : 1;
    }
    int before = p->varying;
    int rhs = zs_w_expr(p, 1);
    if (j && (p->divergent || before != p->varying)) {
      p->symbols[j].varying = 1;
    }
    if (!zs_w_fit(t, rhs) && (zs_w_eq(p, op, "=") || !zs_w_fit(t % 10, rhs))) {
      zs_w_fail(p, "assignment type mismatch");
    }
  } else if (!zs_w_eq(p, i + 1, "(") || !zs_w_eq(p, p->i - 1, ")")) {
    zs_w_fail(p, "expected call or assignment");
  } else if (t &&
             (j ? p->symbols[j].kind != zs_w_func || p->symbols[j].attr.must_use
                : !zs_w_in(
                      p, i,
                      "atomicLoad atomicAdd atomicSub atomicMax atomicMin atomicAnd "
                      "atomicOr atomicXor atomicExchange atomicCompareExchangeWeak"))) {
    zs_w_fail(p, "call result must be used");
  }
}

static int zs_w_block(zs_w_parser *p);

static int zs_w_statement(zs_w_parser *p) {
  if (zs_w_take(p, ";")) {
    return 0;
  }
  if (zs_w_at(p, "{")) {
    return zs_w_block(p);
  }
  if (zs_w_take(p, "if")) {
    int outer = p->divergent;
    int all = 1;
    for (;;) {
      int before = p->varying;
      zs_w_cond(p);
      p->divergent |= before != p->varying;
      if (!zs_w_block(p)) {
        all = 0;
      }
      if (!zs_w_take(p, "else")) {
        p->divergent = outer;
        return 0;
      }
      if (!zs_w_take(p, "if")) {
        int last = zs_w_block(p);
        p->divergent = outer;
        return last && all;
      }
    }
  }
  if (zs_w_take(p, "switch")) {
    int outer = p->divergent, before = p->varying;
    int t = zs_w_expr(p, 1);
    p->divergent |= before != p->varying;
    if (t != 2 && t != 3 && t != 6 && t != 9) {
      zs_w_fail(p, "integer switch required");
    }
    zs_w_need(p, "{");
    p->switches++;
    int def = 0, all = 1;
    while (!p->failed && !zs_w_at(p, "}")) {
      if (zs_w_take(p, "default")) {
        def++;
      } else {
        zs_w_need(p, "case");
        do {
          if (zs_w_take(p, "default")) {
            def++;
          } else {
            zs_w_expr(p, 1);
          }
        } while (zs_w_take(p, ",") && !zs_w_in(p, p->i, ": {"));
      }
      zs_w_take(p, ":");
      if (!zs_w_block(p)) {
        all = 0;
      }
    }
    zs_w_need(p, "}");
    if (def != 1) {
      zs_w_fail(p, "switch needs one default");
    }
    p->switches--;
    p->divergent = outer;
    return all;
  }
  if (zs_w_in(p, p->i, "while loop for")) {
    int save = p->ns, outer = p->divergent, before = p->varying;
    p->scope++;
    if (zs_w_take(p, "while")) {
      zs_w_cond(p);
    } else if (zs_w_take(p, "for")) {
      zs_w_need(p, "(");
      if (!zs_w_at(p, ";")) {
        zs_w_simple(p);
      }
      zs_w_need(p, ";");
      if (!zs_w_at(p, ";")) {
        zs_w_cond(p);
      }
      zs_w_need(p, ";");
      if (!zs_w_at(p, ")")) {
        zs_w_simple(p);
      }
      zs_w_need(p, ")");
    } else {
      zs_w_need(p, "loop");
    }
    p->divergent |= before != p->varying;
    p->loops++;
    zs_w_block(p);
    p->loops--;
    p->divergent = outer;
    p->scope--;
    p->ns = save;
    return 0;
  }
  if (zs_w_take(p, "continuing")) {
    if (!p->loops) {
      zs_w_fail(p, "continuing outside loop");
    }
    zs_w_block(p);
    return 0;
  }
  int ret = 0;
  if (zs_w_take(p, "return")) {
    int t = zs_w_at(p, ";") ? 0 : zs_w_expr(p, 1);
    if (!zs_w_fit(p->symbols[p->fn].type, t)) {
      zs_w_fail(p, "return type mismatch");
    }
    ret = 1;
  } else if (zs_w_take(p, "break")) {
    if (!p->loops && !p->switches) {
      zs_w_fail(p, "break outside loop or switch");
    }
    if (zs_w_take(p, "if")) {
      zs_w_cond(p);
    }
  } else if (zs_w_take(p, "continue")) {
    if (!p->loops) {
      zs_w_fail(p, "continue outside loop");
    }
  } else if (zs_w_take(p, "discard")) {
    p->symbols[p->fn].restricted |= 2;
  } else if (zs_w_take(p, "const_assert")) {
    if (zs_w_constant_expr(p, 1, 1) != 1) {
      zs_w_fail(p, "assertion requires bool");
    }
    if (p->known && !p->value) {
      zs_w_fail(p, "assertion failed");
    }
  } else {
    zs_w_simple(p);
  }
  zs_w_need(p, ";");
  return ret;
}

static int zs_w_block(zs_w_parser *p) {
  if (++p->scope > 96) {
    return zs_w_fail(p, "block nesting limit");
  }
  int save = p->ns, ret = 0;
  zs_w_need(p, "{");
  while (!p->failed && !zs_w_at(p, "}")) {
    if (zs_w_statement(p)) {
      ret = 1;
    }
  }
  zs_w_need(p, "}");
  p->ns = save;
  p->scope--;
  return ret;
}

static int zs_w_io(zs_w_parser *p, int stage, int out, int type, zs_w_attr *a) {
  int b = a->builtin;
  if (a->location) {
    if (stage == 3 || type >= 100 || type % 10 == 1) {
      zs_w_fail(p, "invalid location type or stage");
    }
    return 0;
  }
  if (!b) {
    return zs_w_fail(p, "missing entry IO attribute");
  }
  int expected = 3, allowed = 0;
  if (a->position) {
    expected = 44;
    allowed = (stage == 1 && out) || (stage == 2 && !out);
  } else if (zs_w_in(p, b, "vertex_index instance_index")) {
    allowed = stage == 1 && !out;
  } else if (zs_w_in(p, b,
                     "local_invocation_id global_invocation_id workgroup_id "
                     "num_workgroups")) {
    allowed = stage == 3 && !out;
    expected = 33;
  } else if (zs_w_in(p, b, "local_invocation_index subgroup_id num_subgroups")) {
    allowed = stage == 3 && !out;
  } else if (zs_w_in(p, b, "subgroup_invocation_id subgroup_size")) {
    allowed = stage != 1 && !out;
  } else if (zs_w_eq(p, b, "clip_distances")) {
    allowed = stage == 1 && out;
    expected = type;
  } else {
    allowed = stage == 2 &&
              (zs_w_eq(p, b, "sample_mask") || out == zs_w_eq(p, b, "frag_depth"));
    if (zs_w_eq(p, b, "front_facing")) {
      expected = 1;
    }
    if (zs_w_eq(p, b, "frag_depth")) {
      expected = 4;
    }
  }
  if (!allowed || type != expected) {
    zs_w_fail(p, "invalid builtin stage or type");
  }
  return a->position;
}

static int zs_w_interface(zs_w_parser *p, int stage, int out, int type, zs_w_attr *a) {
  if (type > 1000 && p->types[type - 1000].kind == zs_w_struct) {
    zs_w_symbol *v = &p->symbols[p->types[type - 1000].element];
    int pos = 0;
    for (int k = 0; k < v->count; k++) {
      zs_w_symbol *f = &p->fields[v->first + k];
      pos += zs_w_io(p, stage, out, f->type, &f->attr);
    }
    return pos;
  }
  return zs_w_io(p, stage, out, type, a);
}

static void zs_w_signature(zs_w_parser *p, int fn, zs_w_attr *a) {
  int name = zs_w_name(p);
  int j = zs_w_add(p, name, fn ? zs_w_func : zs_w_struct, 0);
  zs_w_symbol *v = &p->symbols[j];
  v->attr = *a;
  v->first = p->nf;
  zs_w_need(p, fn ? "(" : "{");
  const char *end = fn ? ")" : "}";
  while (!p->failed && !zs_w_at(p, end)) {
    zs_w_symbol *f = &p->fields[p->nf++];
    zs_w_attrs(p, &f->attr);
    if (f->attr.must_use) {
      zs_w_fail(p, "must_use requires a function");
    }
    f->name = zs_w_name(p);
    zs_w_need(p, ":");
    f->type = zs_w_type(p, 0);
    for (int k = 0; k < v->count; k++) {
      zs_w_symbol *g = &p->fields[v->first + k];
      if (zs_w_same(p, f->name, g->name) ||
          zs_w_same(p, f->attr.location, g->attr.location) ||
          zs_w_same(p, f->attr.builtin, g->attr.builtin)) {
        zs_w_fail(p, "duplicate field or IO");
      }
    }
    if (a->stage) {
      zs_w_interface(p, a->stage, 0, f->type, &f->attr);
    }
    v->count++;
    if (!zs_w_take(p, ",")) {
      break;
    }
  }
  zs_w_need(p, end);
  if (!fn) {
    if (!v->count) {
      zs_w_fail(p, "empty struct");
    }
    v->type = zs_w_make(p, zs_w_struct, j, 0);
    return;
  }
  int pos = 0;
  if (zs_w_take(p, "->")) {
    zs_w_attr r;
    zs_w_attrs(p, &r);
    if (r.must_use) {
      zs_w_fail(p, "must_use requires a function");
    }
    v->type = zs_w_type(p, 0);
    if (a->stage) {
      pos = zs_w_interface(p, a->stage, 1, v->type, &r);
    }
  }
  if (a->must_use && !v->type) {
    zs_w_fail(p, "must_use requires a return type");
  }
  if (a->stage == 1 && pos != 1) {
    zs_w_fail(p, "vertex requires position output");
  }
  if (a->stage == 3 && v->type) {
    zs_w_fail(p, "compute cannot return a value");
  }
  if ((a->stage == 3) != a->work) {
    zs_w_fail(p, "workgroup_size required only on compute");
  }
  v->body = p->i;
  zs_w_need(p, "{");
  int depth = 1;
  while (!p->failed && depth && p->i < p->end) {
    if (zs_w_at(p, "{")) {
      depth++;
    }
    if (zs_w_at(p, "}")) {
      depth--;
    }
    p->i++;
  }
  if (depth) {
    zs_w_fail(p, "unclosed function");
  }
}

/* Propagate stage restrictions through the call graph, including helpers
 * shared by multiple entry points. Each token represents at most one call. */
static void zs_w_visit(zs_w_parser *p, int j, int depth) {
  zs_w_symbol *v = &p->symbols[j];
  if (v->visiting == 2 || p->failed) {
    return;
  }
  if (v->visiting || depth > 128) {
    zs_w_fail(p, "cyclic or excessively deep call graph");
    return;
  }
  v->visiting = 1;
  for (int i = v->calls; i && !p->failed; i = p->tokens[i].next) {
    int k = p->tokens[i].callee;
    p->i = i;
    if (p->symbols[k].kind != zs_w_func) {
      continue;
    }
    zs_w_visit(p, k, depth + 1);
    if (p->tokens[i].divergent && (p->symbols[k].restricted & 4)) {
      p->i = i;
      zs_w_fail(p, "call requires uniform control flow");
    }
    v->restricted |= p->symbols[k].restricted;
  }
  v->visiting = 2;
  int stage = v->attr.stage;
  if (stage &&
      (((v->restricted & 1) && stage != 3) || ((v->restricted & 2) && stage != 2))) {
    p->i = v->name;
    zs_w_fail(p, "operation unavailable in entry stage");
  }
}

/* Binding uniqueness is per statically accessed entry interface. */
static void zs_w_resources(zs_w_parser *p, int j, int entry, int depth) {
  if (depth > 129) {
    zs_w_fail(p, "excessively deep resource graph");
    return;
  }
  zs_w_symbol *v = &p->symbols[j];
  if (v->seen == entry || p->failed) {
    return;
  }
  v->seen = entry;
  if (v->attr.binding) {
    for (int k = 1; k <= p->ns; k++) {
      zs_w_symbol *b = &p->symbols[k];
      if (k != j && b->seen == entry && b->attr.binding &&
          v->attr.group_id == b->attr.group_id &&
          v->attr.binding_id == b->attr.binding_id) {
        p->i = v->name;
        zs_w_fail(p, "duplicate resource binding in entry interface");
        return;
      }
    }
  } else {
    for (int i = v->calls; i && !p->failed; i = p->tokens[i].next) {
      zs_w_resources(p, p->tokens[i].callee, entry, depth + 1);
    }
  }
}

static void zs_w_module(zs_w_parser *p, const char *stage, const char *entry) {
  int declarations = 0;
  while (!p->failed && p->i < p->end) {
    if (zs_w_take(p, ";")) {
      declarations = 1;
      continue;
    }
    if (declarations && zs_w_in(p, p->i, "enable requires diagnostic")) {
      zs_w_fail(p, "directive after declaration");
      return;
    }
    if (zs_w_in(p, p->i, "enable requires")) {
      int enable = zs_w_take(p, "enable");
      if (!enable) {
        zs_w_need(p, "requires");
      }
      do {
        int feature = zs_w_name(p);
        /* WGSL 4.1 distinguishes opt-in extensions from language extensions. */
        const char *names =
            enable
                ? "f16 clip_distances dual_source_blending subgroups primitive_index "
                  "subgroup_size_control atomic_vec2u_min_max"
                : "readonly_and_readwrite_storage_textures "
                  "packed_4x8_integer_dot_product unrestricted_pointer_parameters "
                  "pointer_composite_access uniform_buffer_standard_layout subgroup_id "
                  "subgroup_uniformity texture_and_sampler_let texture_formats_tier1 "
                  "linear_indexing immediate_address_space fragment_depth buffer_view "
                  "swizzle_assignment atomic_vec2u_min_max";
        if (p->failed) {
          return;
        }
        if (!zs_w_in(p, feature, names)) {
          p->i = feature;
          zs_w_fail(p,
                    enable ? "unknown enable extension" : "unknown language extension");
          return;
        }
        if (enable && zs_w_eq(p, feature, "f16")) {
          p->f16 = 1;
        }
      } while (zs_w_take(p, ",") && !zs_w_at(p, ";"));
      zs_w_need(p, ";");
      continue;
    }
    if (zs_w_take(p, "diagnostic")) {
      zs_w_need(p, "(");
      zs_w_name(p);
      zs_w_need(p, ",");
      zs_w_name(p);
      if (zs_w_take(p, ".")) {
        zs_w_name(p);
      }
      zs_w_need(p, ")");
      zs_w_need(p, ";");
      continue;
    }
    declarations = 1;
    if (zs_w_at(p, "const_assert")) {
      zs_w_statement(p);
      continue;
    }
    zs_w_attr a;
    zs_w_attrs(p, &a);
    if (a.must_use && !zs_w_at(p, "fn")) {
      zs_w_fail(p, "must_use requires a function");
    }
    if ((a.stage || a.work) && !zs_w_at(p, "fn")) {
      zs_w_fail(p, "stage requires function");
    }
    if ((a.group || a.binding) && !zs_w_at(p, "var")) {
      zs_w_fail(p, "binding requires variable");
    }
    if (zs_w_take(p, "fn")) {
      zs_w_signature(p, 1, &a);
    } else if (zs_w_take(p, "struct")) {
      zs_w_signature(p, 0, &a);
    } else {
      if (zs_w_take(p, "alias")) {
        int name = zs_w_name(p);
        zs_w_need(p, "=");
        int t = zs_w_type(p, 0);
        zs_w_add(p, name, zs_w_alias, t);
      } else {
        zs_w_decl(p, &a);
      }
      zs_w_need(p, ";");
    }
  }
  int found = !*stage && !*entry;
  for (int j = 1; j <= p->ns && !p->failed; j++) {
    zs_w_symbol *v = &p->symbols[j];
    if (v->kind != zs_w_func) {
      continue;
    }
    int st = v->attr.stage;
    if (st &&
        (!*stage || !strcmp(stage, st == 1   ? "vertex"
                                   : st == 2 ? "fragment"
                                             : "compute")) &&
        (!*entry || zs_w_eq(p, v->name, entry))) {
      found = 1;
    }
    int save = p->ns;
    p->fn = j;
    p->i = v->body;
    p->scope = 1;
    for (int k = 0; k < v->count; k++) {
      zs_w_symbol *f = &p->fields[v->first + k];
      int param = zs_w_add(p, f->name, zs_w_const, f->type);
      p->symbols[param].varying =
          st && !zs_w_in(p, f->attr.builtin, "workgroup_id num_workgroups");
    }
    if (!zs_w_block(p) && v->type) {
      zs_w_fail(p, "missing return");
    }
    p->scope = 0;
    p->ns = save;
  }
  for (int j = 1; j <= p->ns && !p->failed; j++) {
    if (p->symbols[j].kind == zs_w_func) {
      zs_w_visit(p, j, 0);
    }
  }
  for (int j = 1; j <= p->ns && !p->failed; j++) {
    if (p->symbols[j].attr.stage) {
      zs_w_resources(p, j, j, 0);
    }
  }
  if (!found) {
    zs_w_fail(p, "entry point or stage not found");
  }
}

static inline int zs_wgsl(const char *source, const char *stage, const char *entry,
                          char *error, int capacity) {
  if (error && capacity > 0) {
    error[0] = 0;
  }
  if (!source || strlen(source) > 16777216) {
    if (error && capacity > 0) {
      snprintf(error, capacity, "WGSL: invalid source or source too large");
    }
    return 0;
  }
  zs_w_parser state;
  memset(&state, 0, sizeof state);
  zs_w_parser *p = &state;
  p->source = source;
  p->error = error;
  p->cap = capacity;
  p->i = 1;
  p->tokens = calloc(strlen(source) + 4, sizeof(zs_w_token));
  if (!p->tokens) {
    if (error && capacity > 0) {
      snprintf(error, capacity, "WGSL: out of memory");
    }
    return 0;
  }
  p->tokens[0].s = source;
  zs_w_lex(p);
  p->limit = p->end + 1;
  if (!p->failed) {
    p->symbols = calloc(p->limit + 1, sizeof(zs_w_symbol));
    p->fields = calloc(p->limit + 1, sizeof(zs_w_symbol));
    p->types = calloc(p->limit + 1, sizeof(zs_w_composite));
    if (!p->symbols || !p->fields || !p->types) {
      zs_w_fail(p, "out of memory");
    } else {
      zs_w_module(p, stage ? stage : "", entry ? entry : "");
    }
  }
  free(p->types);
  free(p->fields);
  free(p->symbols);
  free(p->tokens);
  return !p->failed;
}
#endif
