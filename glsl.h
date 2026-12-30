#ifndef ZS_GLSL_H
#define ZS_GLSL_H

/* Streaming GLSL front end. Source offsets keep identifiers untruncated and
 * avoid allocation. Scalar/vector types encode family * 10 + lane count.
 * Matrices encode columns and rows. Negative expression types are writable. */
typedef struct {
  int name, type, scope, owner, arity, args[16], defined;
} zs_g_symbol;

typedef struct {
  const char *s, *entry;
  char *error;
  int cap, pos, tok, end, number, bad, stage, found, depth, scope, count, loops,
      switches, result, returned, version;
  zs_g_symbol symbols[512];
} zs_g_parser;

static inline int zs_g_fail(zs_g_parser *p, const char *msg) {
  if (!p->bad && p->error && p->cap > 0) {
    int line = 1, col = 1, n = 0, i, j;
    char digits[12];
    for (i = 0; i < p->tok; i++) {
      if (p->s[i] == '\n') {
        line++;
        col = 1;
      } else {
        col++;
      }
    }
    for (j = 0; j < 2; j++) {
      int k = 0, v = j ? col : line;
      do {
        digits[k++] = (char)('0' + v % 10);
        v /= 10;
      } while (v);
      while (k && n < p->cap - 1) {
        p->error[n++] = digits[--k];
      }
      if (n < p->cap - 1) {
        p->error[n++] = ':';
      }
    }
    if (n < p->cap - 1) {
      p->error[n++] = ' ';
    }
    for (i = 0; msg[i] && n < p->cap - 1; i++) {
      p->error[n++] = msg[i];
    }
    p->error[n] = 0;
  }
  p->bad = 1;
  return 0;
}

static inline int zs_g_digit(int c) {
  return c >= '0' && c <= '9';
}

static inline int zs_g_alpha(int c) {
  return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static inline int zs_g_id(int c) {
  return zs_g_alpha(c) || zs_g_digit(c);
}

static inline int zs_g_has(const char *s, int c) {
  int i = 0;
  while (s[i]) {
    if (s[i++] == c) {
      return 1;
    }
  }
  return 0;
}

static inline int zs_g_equal(const char *a, const char *b) {
  int i = 0;
  while (a[i] && a[i] == b[i]) {
    i++;
  }
  return a[i] == b[i];
}

static inline int zs_g_in(const char *s, int size, const char *words) {
  int i = 0;
  while (words[i]) {
    int start = i, k = 0;
    while (words[i] && words[i] != ' ') {
      i++;
    }
    if (i - start == size) {
      while (k < size && s[k] == words[start + k]) {
        k++;
      }
      if (k == size) {
        return 1;
      }
    }
    if (words[i]) {
      i++;
    }
  }
  return 0;
}

static inline int zs_g_is(zs_g_parser *p, const char *w) {
  return zs_g_in(p->s + p->tok, p->end - p->tok, w);
}

static inline int zs_g_named(zs_g_parser *p, int start, const char *w) {
  int n = 0;
  while (zs_g_id(p->s[start + n])) {
    n++;
  }
  return zs_g_in(p->s + start, n, w);
}

static inline void zs_g_next(zs_g_parser *p) {
  const char *s = p->s;
  int i = p->pos, c;
  p->number = 0;
  for (;;) {
    while (zs_g_has(" \t\r\n\v\f", s[i])) {
      i++;
    }
    p->tok = i;
    if (s[i] == '/' && s[i + 1] == '/') {
      while (s[i] && s[i] != '\n') {
        i++;
      }
      continue;
    }
    if (s[i] == '/' && s[i + 1] == '*') {
      i += 2;
      while (s[i] && !(s[i] == '*' && s[i + 1] == '/')) {
        i++;
      }
      if (!s[i]) {
        zs_g_fail(p, "unterminated comment");
        break;
      }
      i += 2;
      continue;
    }
    if (s[i] != '#') {
      break;
    }
    i++;
    while (zs_g_has(" \t", s[i])) {
      i++;
    }
    int start = i;
    while (zs_g_alpha(s[i])) {
      i++;
    }
    if (zs_g_in(s + start, i - start, "version")) {
      while (zs_g_has(" \t", s[i])) {
        i++;
      }
      start = i;
      while (zs_g_digit(s[i])) {
        i++;
      }
      if (p->version || p->pos ||
          !zs_g_in(
              s + start, i - start,
              "100 110 120 130 140 150 300 310 320 330 400 410 420 430 440 450 460")) {
        zs_g_fail(p, "invalid #version");
      }
      p->version = 1;
    } else if (!zs_g_in(s + start, i - start, "extension pragma line")) {
      zs_g_fail(p, "unsupported preprocessor directive");
    }
    while (s[i] && s[i] != '\n') {
      i++;
    }
  }
  c = s[i];
  if (zs_g_alpha(c)) {
    while (zs_g_id(s[i])) {
      i++;
    }
  } else if (zs_g_digit(c) || (c == '.' && zs_g_digit(s[i + 1]))) {
    p->number = 21;
    if (c == '0' && zs_g_has("xX", s[i + 1])) {
      i += 2;
      int start = i;
      while (zs_g_digit(s[i]) || zs_g_has("abcdefABCDEF", s[i])) {
        i++;
      }
      if (start == i) {
        zs_g_fail(p, "expected hex digits");
      }
    } else {
      while (zs_g_digit(s[i])) {
        i++;
      }
      if (s[i] == '.') {
        p->number = 41;
        i++;
        while (zs_g_digit(s[i])) {
          i++;
        }
      }
      if (zs_g_has("eE", s[i])) {
        p->number = 41;
        i++;
        if (zs_g_has("+-", s[i])) {
          i++;
        }
        if (!zs_g_digit(s[i])) {
          zs_g_fail(p, "missing exponent");
        }
        while (zs_g_digit(s[i])) {
          i++;
        }
      }
    }
    if (p->number == 21 && zs_g_has("uU", s[i])) {
      i++;
      p->number = 31;
    } else if (p->number == 41 && zs_g_has("fF", s[i])) {
      i++;
    } else if (p->number == 41 && zs_g_has("lL", s[i]) && zs_g_has("fF", s[i + 1])) {
      i += 2;
      p->number = 51;
    }
    if (zs_g_alpha(s[i])) {
      zs_g_fail(p, "invalid number");
    }
  } else if (c) {
    i++;
    if (s[i] == c && zs_g_has("+-<>&|^", c)) {
      i++;
      if (zs_g_has("<>", c) && s[i] == '=') {
        i++;
      }
    } else if (s[i] == '=' && zs_g_has("+-*/%!=<>&|^", c)) {
      i++;
    }
  }
  p->end = i;
  p->pos = i;
}

static inline int zs_g_take(zs_g_parser *p, const char *w) {
  if (!p->bad && zs_g_is(p, w)) {
    zs_g_next(p);
    return 1;
  }
  return 0;
}

static inline int zs_g_need(zs_g_parser *p, const char *w) {
  return zs_g_take(p, w) || zs_g_fail(p, "unexpected token or missing delimiter");
}

static inline int zs_g_name(zs_g_parser *p) {
  int n = p->tok;
  if (!zs_g_alpha(p->s[n]) ||
      zs_g_is(p, "return if else for while do break continue discard switch case "
                 "default true false struct void")) {
    return zs_g_fail(p, "expected identifier");
  }
  zs_g_next(p);
  return n;
}

static inline int zs_g_same(zs_g_parser *p, int a, int b) {
  const char *s = p->s;
  while (zs_g_id(s[a]) && s[a] == s[b]) {
    a++;
    b++;
  }
  return !zs_g_id(s[a]) && !zs_g_id(s[b]);
}

static inline int zs_g_lookup(zs_g_parser *p, int n, int owner) {
  int i;
  for (i = p->count - 1; i >= 0; i--) {
    if (p->symbols[i].owner == owner && zs_g_same(p, p->symbols[i].name, n)) {
      return i;
    }
  }
  return -1;
}

static inline int zs_g_add(zs_g_parser *p, int n, int t, int owner) {
  int i = zs_g_lookup(p, n, owner);
  if (i >= 0 && p->symbols[i].scope == p->scope && owner != -2) {
    return zs_g_fail(p, "duplicate declaration");
  }
  if (p->count >= 512) {
    return zs_g_fail(p, "symbol limit exceeded");
  }
  i = p->count++;
  zs_g_symbol *v = &p->symbols[i];
  v->name = n;
  v->type = t;
  v->scope = p->scope;
  v->owner = owner;
  v->arity = 0;
  v->defined = 0;
  return i;
}

static inline int zs_g_type(zs_g_parser *p, int n) {
  const char *s = p->s + n;
  int i = 0, f = 40;
  while (zs_g_id(s[i])) {
    i++;
  }
  if (zs_g_named(p, n, "void")) {
    return 1;
  }
  if (zs_g_named(p, n, "bool")) {
    return 11;
  }
  if (zs_g_named(p, n, "int")) {
    return 21;
  }
  if (zs_g_named(p, n, "uint atomic_uint")) {
    return 31;
  }
  if (zs_g_named(p, n, "float")) {
    return 41;
  }
  if (zs_g_named(p, n, "double")) {
    return 51;
  }
  if (i > 1 && zs_g_has("biud", s[0]) && !(i >= 5 && zs_g_in(s, 5, "image"))) {
    f = s[0] == 'b' ? 10 : s[0] == 'i' ? 20 : s[0] == 'u' ? 30 : 50;
    s++;
    i--;
  }
  if (i == 4 && zs_g_in(s, 3, "vec") && zs_g_has("234", s[3])) {
    return f + s[3] - '0';
  }
  if ((i == 4 || (i == 6 && s[4] == 'x' && zs_g_has("234", s[5]))) &&
      zs_g_in(s, 3, "mat") && zs_g_has("234", s[3]) && f >= 40) {
    return (f == 40 ? 100 : 200) + (s[3] - '0') * 10 + s[i - 1] - '0';
  }
  int sampler = i > 7 && zs_g_in(s, 7, "sampler");
  int image = i > 5 && zs_g_in(s, 5, "image");
  if ((sampler || image) && f >= 20 && f <= 40) {
    int prefix = sampler ? 7 : 5;
    const char *suffix = s + prefix;
    int len = i - prefix;
    int width = zs_g_in(suffix, len, "1D Buffer")                        ? 1
                : zs_g_in(suffix, len, "2D Cube 2DRect 1DArray 2DMS")    ? 2
                : zs_g_in(suffix, len, "3D 2DArray CubeArray 2DMSArray") ? 3
                                                                         : 0;
    if (width) {
      return (image ? 350 : 300) + f + width;
    }
    if (sampler && f == 40 &&
        zs_g_in(suffix, len,
                "1DShadow 2DShadow CubeShadow 2DRectShadow 1DArrayShadow 2DArrayShadow "
                "CubeArrayShadow")) {
      return 344;
    }
  }
  if (zs_g_in(s, i, "subpassInput subpassInputMS")) {
    return 300 + f;
  }
  int k = zs_g_lookup(p, n, -1);
  return k < 0 ? 0 : p->symbols[k].type;
}

static inline int zs_g_abs(int t) {
  return t < 0 ? -t : t;
}

static inline int zs_g_match(int a, int b) {
  return a == b || (a >= 21 && a < 60 && b >= 21 && b < a && a % 10 == b % 10);
}

static inline int zs_g_stage(zs_g_parser *p, int stage) {
  return !p->stage || stage == p->stage || zs_g_fail(p, "invalid for shader stage");
}

static inline int zs_g_variable(zs_g_parser *p, int n) {
  int k = zs_g_lookup(p, n, 0);
  if (k >= 0) {
    return p->symbols[k].type;
  }
  if (zs_g_named(p, n, "gl_Position gl_PointSize")) {
    if (p->stage < 4) {
      zs_g_stage(p, 1);
    }
    return zs_g_named(p, n, "gl_Position") ? -44 : -41;
  }
  if (zs_g_named(p, n,
                 "gl_VertexID gl_InstanceID gl_VertexIndex gl_InstanceIndex gl_DrawID "
                 "gl_BaseVertex gl_BaseInstance")) {
    zs_g_stage(p, 1);
    return 21;
  }
  if (zs_g_named(p, n,
                 "gl_FragColor gl_FragCoord gl_FragDepth gl_FrontFacing gl_PointCoord "
                 "gl_SampleID gl_SamplePosition gl_PrimitiveID gl_HelperInvocation")) {
    zs_g_stage(p, 2);
    if (zs_g_named(p, n, "gl_FragColor")) {
      return -44;
    }
    if (zs_g_named(p, n, "gl_FragDepth")) {
      return -41;
    }
    if (zs_g_named(p, n, "gl_FragCoord")) {
      return 44;
    }
    if (zs_g_named(p, n, "gl_PointCoord gl_SamplePosition")) {
      return 42;
    }
    if (zs_g_named(p, n, "gl_SampleID gl_PrimitiveID")) {
      return 21;
    }
    return 11;
  }
  if (zs_g_named(p, n, "gl_TessCoord")) {
    zs_g_stage(p, 6);
    return 43;
  }
  if (zs_g_named(p, n, "gl_TessLevelOuter gl_TessLevelInner")) {
    if (p->stage != 6) {
      zs_g_stage(p, 5);
    }
    return p->stage == 6 ? 1041 : -1041;
  }
  if (zs_g_named(p, n, "gl_InvocationID gl_PrimitiveIDIn gl_PatchVerticesIn")) {
    return 21;
  }
  if (zs_g_named(p, n, "gl_in gl_out")) {
    return zs_g_named(p, n, "gl_in") ? 1999 : -1999;
  }
  if (zs_g_named(p, n,
                 "gl_GlobalInvocationID gl_LocalInvocationID gl_WorkGroupID "
                 "gl_WorkGroupSize gl_NumWorkGroups gl_LocalInvocationIndex")) {
    zs_g_stage(p, 3);
    return zs_g_named(p, n, "gl_LocalInvocationIndex") ? 31 : 33;
  }
  return zs_g_fail(p, "undeclared identifier");
}

static inline int zs_g_expr(zs_g_parser *p, int min);

static inline int zs_g_call(zs_g_parser *p, int n, int t) {
  int args[32] = {0}, writable[32] = {0}, count = 0, total = 0, last = 0, i, k;
  if (!zs_g_take(p, ")")) {
    do {
      if (count == 32) {
        return zs_g_fail(p, "argument limit exceeded");
      }
      int value = zs_g_expr(p, 2);
      int a = zs_g_abs(value);
      writable[count] = value < 0;
      args[count++] = a;
      last = a < 60 ? a % 10 : 1;
      total += last;
    } while (zs_g_take(p, ","));
    zs_g_need(p, ")");
  }
  if (p->bad) {
    return 0;
  }
  if (t) {
    if (t >= 1000) {
      for (i = 0; i < count; i++) {
        if (!zs_g_match(t - 1000, args[i])) {
          return zs_g_fail(p, "array constructor type mismatch");
        }
      }
      return t;
    }
    if (t >= 400) {
      k = 0;
      for (i = 0; i < p->count; i++) {
        if (p->symbols[i].owner == t) {
          if (k >= count || !zs_g_match(zs_g_abs(p->symbols[i].type), args[k++])) {
            return zs_g_fail(p, "struct argument mismatch");
          }
        }
      }
      if (k == count) {
        return t;
      }
    } else if (t > 1 && t < 300 && count) {
      int need = t < 60 ? t % 10 : t % 10 * (t / 10 % 10);
      if (count == 1 && ((args[0] < 60 && args[0] % 10 == 1) ||
                         (t >= 100 && args[0] >= 100 && args[0] < 300))) {
        return t;
      }
      for (i = 0; i < count; i++) {
        if (args[i] >= 60 || args[i] <= 1) {
          return zs_g_fail(p, "invalid constructor component");
        }
      }
      if (total >= need && total - last < need) {
        return t;
      }
    }
    return zs_g_fail(p, "invalid constructor arguments");
  }
  for (i = p->count - 1; i >= 0; i--) {
    zs_g_symbol *v = &p->symbols[i];
    if (v->owner == -2 && v->arity == count && zs_g_same(p, v->name, n)) {
      for (k = 0; k < count; k++) {
        if (!zs_g_match(v->args[k], args[k])) {
          break;
        }
      }
      if (k == count) {
        return v->type;
      }
    }
  }
  int a = args[0], b = args[1], c = args[2], lanes = a % 10;
  int scalar = a - lanes + 1;
  int numeric = a >= 21 && a <= 54;
  int integer = a >= 21 && a <= 34;
  int floating = a >= 41 && a <= 54;
  int matrix = a >= 100 && a < 300;
  int square = matrix && a / 10 % 10 == lanes;
  if ((!count && zs_g_named(p, n, "EmitVertex EndPrimitive")) ||
      (count == 1 && a == 21 &&
       zs_g_named(p, n, "EmitStreamVertex EndStreamPrimitive"))) {
    zs_g_stage(p, 4);
    return 1;
  }
  if (!count && zs_g_named(p, n, "ftransform")) {
    zs_g_stage(p, 1);
    return 44;
  }
  if (!count && p->stage == 5 && zs_g_named(p, n, "barrier")) {
    return 1;
  }
  if (!count && zs_g_named(p, n, "barrier groupMemoryBarrier memoryBarrierShared")) {
    zs_g_stage(p, 3);
    return 1;
  }
  if (!count && zs_g_named(p, n,
                           "memoryBarrier memoryBarrierBuffer memoryBarrierImage "
                           "memoryBarrierAtomicCounter")) {
    return 1;
  }
  if (count == 1 && a == 11 &&
      zs_g_named(p, n, "anyInvocation allInvocations allInvocationsEqual")) {
    return 11;
  }
  if (a >= 41 && a <= 44 &&
      ((count == 1 &&
        zs_g_named(p, n,
                   "dFdx dFdy fwidth dFdxFine dFdyFine fwidthFine dFdxCoarse "
                   "dFdyCoarse fwidthCoarse interpolateAtCentroid")) ||
       (count == 2 && ((b == 21 && zs_g_named(p, n, "interpolateAtSample")) ||
                       (b == 42 && zs_g_named(p, n, "interpolateAtOffset")))))) {
    zs_g_stage(p, 2);
    return a;
  }
  if (count == 1) {
    if (numeric && zs_g_named(p, n, "abs sign")) {
      return a;
    }
    if (numeric &&
        zs_g_named(p, n,
                   "radians degrees sin cos tan asin acos atan sinh cosh tanh asinh "
                   "acosh atanh exp log exp2 log2 sqrt inversesqrt floor trunc round "
                   "roundEven ceil fract normalize")) {
      return integer ? 40 + lanes : a;
    }
    if (matrix && zs_g_named(p, n, "transpose")) {
      return a / 100 * 100 + lanes * 10 + a / 10 % 10;
    }
    if (square && zs_g_named(p, n, "inverse")) {
      return a;
    }
    if (square && zs_g_named(p, n, "determinant")) {
      return a >= 200 ? 51 : 41;
    }
    if (numeric && zs_g_named(p, n, "length")) {
      return scalar == 51 ? 51 : 41;
    }
    if (a >= 12 && a <= 14 && zs_g_named(p, n, "any all")) {
      return 11;
    }
    if (a >= 12 && a <= 14 && zs_g_named(p, n, "not")) {
      return a;
    }
    if (floating && zs_g_named(p, n, "isnan isinf")) {
      return 10 + lanes;
    }
    if (integer && zs_g_named(p, n, "bitfieldReverse")) {
      return a;
    }
    if (integer && zs_g_named(p, n, "bitCount findLSB findMSB")) {
      return 20 + lanes;
    }
    if (scalar == 41 && zs_g_named(p, n, "floatBitsToInt")) {
      return 20 + lanes;
    }
    if (scalar == 41 && zs_g_named(p, n, "floatBitsToUint")) {
      return 30 + lanes;
    }
    if ((scalar == 21 && zs_g_named(p, n, "intBitsToFloat")) ||
        (scalar == 31 && zs_g_named(p, n, "uintBitsToFloat"))) {
      return 40 + lanes;
    }
    if (a == 32 && zs_g_named(p, n, "packDouble2x32")) {
      return 51;
    }
    if (numeric && lanes == 1 && zs_g_named(p, n, "unpackDouble2x32")) {
      return 32;
    }
    if (a == 42 && zs_g_named(p, n, "packHalf2x16 packSnorm2x16 packUnorm2x16")) {
      return 31;
    }
    if (a == 44 && zs_g_named(p, n, "packSnorm4x8 packUnorm4x8")) {
      return 31;
    }
    if (a == 31 && zs_g_named(p, n, "unpackHalf2x16 unpackSnorm2x16 unpackUnorm2x16")) {
      return 42;
    }
    if (a == 31 && zs_g_named(p, n, "unpackSnorm4x8 unpackUnorm4x8")) {
      return 44;
    }
    if (floating && zs_g_named(p, n, "noise1 noise2 noise3 noise4")) {
      return 40 + p->s[n + 5] - '0';
    }
  }
  if (count == 2) {
    if (floating && a == b && zs_g_named(p, n, "distance dot")) {
      return scalar;
    }
    if (a == b && lanes > 1 &&
        ((numeric &&
          zs_g_named(p, n, "lessThan lessThanEqual greaterThan greaterThanEqual")) ||
         (a < 60 && zs_g_named(p, n, "equal notEqual")))) {
      return 10 + lanes;
    }
    if (a == b && (a == 43 || a == 53) && zs_g_named(p, n, "cross")) {
      return a;
    }
    if (numeric && (a == b || b == scalar) && zs_g_named(p, n, "min max")) {
      return a;
    }
    if (floating && a == b && zs_g_named(p, n, "pow atan reflect")) {
      return a;
    }
    if (floating && (a == b || b == scalar) && zs_g_named(p, n, "mod")) {
      return a;
    }
    if (floating && a == b && writable[1] && zs_g_named(p, n, "modf")) {
      return a;
    }
    if (matrix && a == b && zs_g_named(p, n, "matrixCompMult")) {
      return a;
    }
    if (floating && b / 10 == a / 10 && lanes > 1 && b % 10 > 1 &&
        zs_g_named(p, n, "outerProduct")) {
      return (scalar == 41 ? 100 : 200) + b % 10 * 10 + lanes;
    }
    if (floating && b == 20 + lanes &&
        (zs_g_named(p, n, "ldexp") || (writable[1] && zs_g_named(p, n, "frexp")))) {
      return a;
    }
    if (floating && (a == b || (lanes == 1 && a / 10 == b / 10)) &&
        zs_g_named(p, n, "step")) {
      return b;
    }
    if (integer && lanes == 1 && b == a &&
        zs_g_named(p, n,
                   "atomicAdd atomicMin atomicMax atomicAnd atomicOr atomicXor "
                   "atomicExchange")) {
      return a;
    }
  }
  if (count == 3) {
    if (numeric && b == c && (a == b || b == scalar) && zs_g_named(p, n, "clamp")) {
      return a;
    }
    if (a == b && a < 60 && zs_g_named(p, n, "mix") &&
        ((floating && (c == a || c == scalar)) || c == 10 + lanes)) {
      return a;
    }
    if (floating && a == b && b == c && zs_g_named(p, n, "fma faceforward")) {
      return a;
    }
    if (floating && a == b && c == scalar && zs_g_named(p, n, "refract")) {
      return a;
    }
    if (floating && a == b && (a == c || (lanes == 1 && a / 10 == c / 10)) &&
        zs_g_named(p, n, "smoothstep")) {
      return c;
    }
    if (integer && b == 21 && c == 21 && zs_g_named(p, n, "bitfieldExtract")) {
      return a;
    }
    if (integer && lanes == 1 && a == b && b == c &&
        zs_g_named(p, n, "atomicCompSwap")) {
      return a;
    }
    if (scalar == 31 && a == b && b == c && writable[2] &&
        zs_g_named(p, n, "uaddCarry usubBorrow")) {
      return a;
    }
  }
  if (count == 4 && integer && a == b) {
    if (c == 21 && args[3] == 21 && zs_g_named(p, n, "bitfieldInsert")) {
      return a;
    }
    if (a == c && a == args[3] && writable[2] && writable[3] &&
        ((scalar == 31 && zs_g_named(p, n, "umulExtended")) ||
         (scalar == 21 && zs_g_named(p, n, "imulExtended")))) {
      return 1;
    }
  }
  if (a == 31 &&
      ((count == 1 &&
        zs_g_named(p, n,
                   "atomicCounter atomicCounterIncrement atomicCounterDecrement")) ||
       (count == 2 && b == 31 &&
        zs_g_named(p, n,
                   "atomicCounterAdd atomicCounterSubtract atomicCounterMin "
                   "atomicCounterMax atomicCounterAnd atomicCounterOr atomicCounterXor "
                   "atomicCounterExchange")) ||
       (count == 3 && b == 31 && c == 31 &&
        zs_g_named(p, n, "atomicCounterCompSwap")))) {
    return 31;
  }
  if (a >= 300 && a < 400) {
    int image = a >= 350;
    int family = (a - (image ? 350 : 300)) / 10 * 10;
    int result = family + (a == 344 ? 1 : 4);
    if (image != (p->s[n] == 'i')) {
      return zs_g_fail(p, "wrong shader resource kind");
    }
    if (count == 1 &&
        zs_g_named(p, n, "textureSamples textureQueryLevels imageSamples")) {
      return 21;
    }
    if (count == 2 && zs_g_named(p, n, "textureQueryLod")) {
      return 42;
    }
    if (count >= 1 && count <= 2 && zs_g_named(p, n, "textureSize imageSize")) {
      return 20 + (lanes == 4 ? 2 : lanes);
    }
    if (count >= 1 && count <= 2 && zs_g_named(p, n, "subpassLoad")) {
      return result;
    }
    if (count >= 2 && count <= 3 &&
        zs_g_named(p, n,
                   "texture texture1D texture2D texture3D textureCube textureProj "
                   "texture1DProj texture2DProj texture3DProj shadow1D shadow2D "
                   "shadow1DProj shadow2DProj texelFetch imageLoad")) {
      return result;
    }
    if (count >= 3 && count <= 4 &&
        zs_g_named(p, n,
                   "textureOffset textureProjOffset textureLod texture1DLod "
                   "texture2DLod texture3DLod textureCubeLod textureProjLod "
                   "texture1DProjLod texture2DProjLod texture3DProjLod shadow1DLod "
                   "shadow2DLod shadow1DProjLod shadow2DProjLod texelFetchOffset")) {
      return result;
    }
    if (count == 4 &&
        zs_g_named(
            p, n,
            "textureGrad textureProjGrad textureLodOffset textureProjLodOffset")) {
      return result;
    }
    if (count == 5 && zs_g_named(p, n, "textureGradOffset textureProjGradOffset")) {
      return result;
    }
    if (count >= 2 && count <= 3 && zs_g_named(p, n, "textureGather")) {
      return result;
    }
    if (count >= 3 && count <= 4 &&
        zs_g_named(p, n, "textureGatherOffset textureGatherOffsets")) {
      return result;
    }
    if (count >= 3 && count <= 4 && zs_g_named(p, n, "imageStore")) {
      return 1;
    }
    if ((count >= 3 && count <= 4 &&
         zs_g_named(p, n,
                    "imageAtomicAdd imageAtomicMin imageAtomicMax imageAtomicAnd "
                    "imageAtomicOr imageAtomicXor imageAtomicExchange")) ||
        (count >= 4 && count <= 5 && zs_g_named(p, n, "imageAtomicCompSwap"))) {
      return family + 1;
    }
  }
  return zs_g_fail(p, "no matching function overload");
}

static inline int zs_g_primary(zs_g_parser *p) {
  int t = 0, n = p->tok;
  if (zs_g_is(p, "- + ! ~ ++ --")) {
    int write = zs_g_is(p, "++ --"), logic = zs_g_is(p, "!");
    zs_g_next(p);
    t = zs_g_expr(p, 15);
    if (write && t >= 0) {
      return zs_g_fail(p, "expected writable operand");
    }
    t = zs_g_abs(t);
    if (logic ? t != 11 : t < 21) {
      return zs_g_fail(p, "invalid unary operand");
    }
    return t;
  }
  if (zs_g_take(p, "(")) {
    t = zs_g_expr(p, 1);
    zs_g_need(p, ")");
  } else if (p->number) {
    t = p->number;
    zs_g_next(p);
  } else if (zs_g_take(p, "true false")) {
    t = 11;
  } else if (zs_g_alpha(p->s[n])) {
    t = zs_g_type(p, n);
    zs_g_next(p);
    if (t && zs_g_take(p, "[")) {
      if (!zs_g_is(p, "]")) {
        zs_g_expr(p, 2);
      }
      zs_g_need(p, "]");
      t += 1000;
    }
    if (zs_g_take(p, "(")) {
      t = zs_g_call(p, n, t);
    } else {
      t = zs_g_variable(p, n);
    }
  } else {
    return zs_g_fail(p, "expected expression");
  }
  while (!p->bad) {
    int a = zs_g_abs(t), sign = t < 0 ? -1 : 1;
    if (zs_g_take(p, "[")) {
      int idx = zs_g_abs(zs_g_expr(p, 1));
      if (idx != 21 && idx != 31) {
        return zs_g_fail(p, "expected integer index");
      }
      zs_g_need(p, "]");
      if (a >= 1000) {
        t = sign * (a - 1000);
      } else if (a < 60 && a % 10 > 1) {
        t = sign * (a - a % 10 + 1);
      } else if (a >= 100 && a < 300) {
        t = sign * ((a < 200 ? 40 : 50) + a % 10);
      } else {
        return zs_g_fail(p, "not indexable");
      }
    } else if (zs_g_take(p, ".")) {
      int m = p->tok, size = p->end - m;
      if (zs_g_take(p, "length")) {
        zs_g_need(p, "(");
        zs_g_need(p, ")");
        t = 21;
      } else if (a == 999 && zs_g_take(p, "gl_Position")) {
        t = sign * 44;
      } else if (a >= 400 && a < 1000) {
        int k = zs_g_lookup(p, zs_g_name(p), a);
        if (k < 0) {
          return zs_g_fail(p, "unknown field");
        }
        t = sign * zs_g_abs(p->symbols[k].type);
      } else {
        const char *sets = "xyzwrgbastpq";
        int group = -1, seen = 0, i;
        if (a >= 60 || size > 4 || !size) {
          return zs_g_fail(p, "invalid swizzle");
        }
        for (i = 0; i < size; i++) {
          int j = 0;
          while (sets[j] && sets[j] != p->s[m + i]) {
            j++;
          }
          if (!sets[j]) {
            return zs_g_fail(p, "invalid swizzle");
          }
          if ((group >= 0 && group != j / 4) || j % 4 >= a % 10) {
            return zs_g_fail(p, "invalid swizzle component");
          }
          group = j / 4;
          if (seen & (1 << j)) {
            sign = 1;
          }
          seen |= 1 << j;
        }
        zs_g_next(p);
        t = sign * (a - a % 10 + size);
      }
    } else if (zs_g_take(p, "++ --")) {
      if (t >= 0 || a < 21) {
        return zs_g_fail(p, "invalid increment");
      }
      t = a;
    } else {
      break;
    }
  }
  return t;
}

static inline int zs_g_prec(zs_g_parser *p) {
  if (zs_g_is(p, ",")) {
    return 1;
  }
  if (zs_g_is(p, "= += -= *= /= %= <<= >>= &= ^= |=")) {
    return 2;
  }
  if (zs_g_is(p, "?")) {
    return 3;
  }
  if (zs_g_is(p, "||")) {
    return 4;
  }
  if (zs_g_is(p, "^^")) {
    return 5;
  }
  if (zs_g_is(p, "&&")) {
    return 6;
  }
  if (zs_g_is(p, "|")) {
    return 7;
  }
  if (zs_g_is(p, "^")) {
    return 8;
  }
  if (zs_g_is(p, "&")) {
    return 9;
  }
  if (zs_g_is(p, "== !=")) {
    return 10;
  }
  if (zs_g_is(p, "< > <= >=")) {
    return 11;
  }
  if (zs_g_is(p, "<< >>")) {
    return 12;
  }
  if (zs_g_is(p, "+ -")) {
    return 13;
  }
  if (zs_g_is(p, "* / %")) {
    return 14;
  }
  return 0;
}

static inline int zs_g_expr(zs_g_parser *p, int min) {
  if (p->bad || ++p->depth > 96) {
    return zs_g_fail(p, "expression nesting limit");
  }
  int t = zs_g_primary(p), prec;
  while (!p->bad && (prec = zs_g_prec(p)) >= min) {
    int a = zs_g_abs(t), mul = zs_g_is(p, "* *="), assign = zs_g_is(p, "="),
        bits = zs_g_is(p, "% & ^ | << >> %= &= ^= |= <<= >>=");
    zs_g_next(p);
    if (prec == 3) {
      if (a != 11) {
        zs_g_fail(p, "expected boolean condition");
      }
      a = zs_g_abs(zs_g_expr(p, 1));
      zs_g_need(p, ":");
    }
    int b = zs_g_abs(zs_g_expr(p, prec <= 3 ? 2 : prec + 1));
    if (prec == 1) {
      t = b;
    } else if (prec == 2 &&
               (t >= 0 || (assign ? !zs_g_match(a, b)
                                  : (!zs_g_match(a, b) && b != a / 10 * 10 + 1)))) {
      zs_g_fail(p, "invalid assignment");
    } else if (prec == 2) {
      t = a;
    } else if (prec == 3 || prec == 10) {
      if (!zs_g_match(a, b) && !zs_g_match(b, a)) {
        zs_g_fail(p, "incompatible operands");
      }
      t = prec == 10 ? 11 : (a > b ? a : b);
    } else if (prec <= 6) {
      if (a != 11 || b != 11) {
        zs_g_fail(p, "expected boolean operands");
      }
      t = 11;
    } else if (a < 21 || b < 21 || a >= 300 || b >= 300 ||
               (bits && (a >= 40 || b >= 40))) {
      zs_g_fail(p, "expected numeric operands");
    } else if (prec == 11) {
      if (a % 10 != 1 || b % 10 != 1) {
        zs_g_fail(p, "expected scalar comparison");
      }
      t = 11;
    } else if (mul && a >= 100 && b % 10 == a / 10 % 10) {
      t = b >= 100 ? a / 100 * 100 + b / 10 % 10 * 10 + a % 10 : b / 10 * 10 + a % 10;
    } else if (mul && b >= 100 && a % 10 == b % 10) {
      t = a / 10 * 10 + b / 10 % 10;
    } else if (a % 10 == 1) {
      t = b;
    } else if (b % 10 == 1) {
      t = a;
    } else if (zs_g_match(a, b) || zs_g_match(b, a)) {
      t = a > b ? a : b;
    } else {
      zs_g_fail(p, "incompatible dimensions");
    }
  }
  p->depth--;
  return t;
}

static inline int zs_g_qual(zs_g_parser *p) {
  int q = 0;
  while (!p->bad) {
    if (zs_g_take(p, "layout")) {
      zs_g_need(p, "(");
      do {
        if (zs_g_is(p, "local_size_x local_size_y local_size_z")) {
          zs_g_stage(p, 3);
        }
        if (zs_g_is(p, "early_fragment_tests")) {
          zs_g_stage(p, 2);
        }
        zs_g_name(p);
        if (zs_g_take(p, "=")) {
          int a = zs_g_abs(zs_g_expr(p, 2));
          if (a != 21 && a != 31) {
            zs_g_fail(p, "expected integer layout value");
          }
        }
      } while (zs_g_take(p, ","));
      zs_g_need(p, ")");
      q |= 4;
    } else if (zs_g_take(p, "const")) {
      q |= 1;
    } else if (zs_g_take(p, "in uniform attribute readonly")) {
      q |= 2;
    } else if (zs_g_take(p, "shared")) {
      zs_g_stage(p, 3);
    } else if (!zs_g_take(p, "out inout varying highp mediump lowp flat smooth "
                             "noperspective centroid sample coherent volatile restrict "
                             "writeonly buffer invariant precise patch")) {
      break;
    }
  }
  return q;
}

static inline int zs_g_array(zs_g_parser *p, int t) {
  while (zs_g_take(p, "[")) {
    if (!zs_g_is(p, "]")) {
      int a = zs_g_abs(zs_g_expr(p, 2));
      if (a != 21 && a != 31) {
        zs_g_fail(p, "invalid array size");
      }
    }
    zs_g_need(p, "]");
    t += 1000;
  }
  return t;
}

static inline int zs_g_readtype(zs_g_parser *p) {
  int t = zs_g_type(p, p->tok);
  if (!t) {
    return zs_g_fail(p, "unknown type");
  }
  zs_g_next(p);
  return zs_g_array(p, t);
}

static inline void zs_g_vars(zs_g_parser *p, int type, int name, int q, int owner) {
  for (;;) {
    int t = zs_g_array(p, type);
    if (t == 1 || zs_g_type(p, name) || zs_g_named(p, name, "main")) {
      zs_g_fail(p, "invalid declaration");
    }
    if (zs_g_take(p, "=")) {
      if (owner || !zs_g_match(t, zs_g_abs(zs_g_expr(p, 2)))) {
        zs_g_fail(p, "initializer type mismatch");
      }
    } else if (q & 1) {
      zs_g_fail(p, "const requires initializer");
    }
    if (p->bad) {
      return;
    }
    zs_g_add(p, name, (q & 3) ? t : -t, owner);
    if (!zs_g_take(p, ",")) {
      break;
    }
    name = zs_g_name(p);
  }
  zs_g_need(p, ";");
}

static inline void zs_g_stmt(zs_g_parser *p);

static inline void zs_g_body(zs_g_parser *p) {
  while (!p->bad && !zs_g_take(p, "}")) {
    zs_g_stmt(p);
  }
}

static inline void zs_g_condition(zs_g_parser *p, int sw) {
  zs_g_need(p, "(");
  int a = zs_g_abs(zs_g_expr(p, 1));
  if (sw ? (a != 21 && a != 31) : a != 11) {
    zs_g_fail(p, "invalid condition type");
  }
  zs_g_need(p, ")");
}

static inline void zs_g_scoped(zs_g_parser *p) {
  int mark = p->count;
  p->scope++;
  zs_g_stmt(p);
  p->scope--;
  p->count = mark;
}

static inline void zs_g_stmt(zs_g_parser *p) {
  if (p->bad || ++p->depth > 96) {
    zs_g_fail(p, "statement nesting limit");
    return;
  }
  int mark = p->count;
  if (zs_g_take(p, "{")) {
    p->scope++;
    zs_g_body(p);
    p->scope--;
    p->count = mark;
  } else if (zs_g_take(p, "if")) {
    zs_g_condition(p, 0);
    zs_g_scoped(p);
    if (zs_g_take(p, "else")) {
      zs_g_scoped(p);
    }
  } else if (zs_g_take(p, "switch")) {
    zs_g_condition(p, 1);
    p->switches++;
    zs_g_need(p, "{");
    p->scope++;
    zs_g_body(p);
    p->scope--;
    p->count = mark;
    p->switches--;
  } else if (zs_g_is(p, "default case")) {
    if (!p->switches) {
      zs_g_fail(p, "case outside switch");
    }
    if (zs_g_take(p, "case")) {
      zs_g_expr(p, 2);
    } else {
      zs_g_need(p, "default");
    }
    zs_g_need(p, ":");
  } else if (zs_g_take(p, "for")) {
    p->scope++;
    zs_g_need(p, "(");
    zs_g_stmt(p);
    if (!zs_g_is(p, ";") && zs_g_abs(zs_g_expr(p, 1)) != 11) {
      zs_g_fail(p, "expected bool");
    }
    zs_g_need(p, ";");
    if (!zs_g_is(p, ")")) {
      zs_g_expr(p, 1);
    }
    zs_g_need(p, ")");
    p->loops++;
    zs_g_scoped(p);
    p->loops--;
    p->scope--;
    p->count = mark;
  } else if (zs_g_is(p, "do while")) {
    int post = zs_g_take(p, "do");
    if (!post) {
      zs_g_need(p, "while");
      zs_g_condition(p, 0);
    }
    p->loops++;
    zs_g_scoped(p);
    p->loops--;
    if (post) {
      zs_g_need(p, "while");
      zs_g_condition(p, 0);
      zs_g_need(p, ";");
    }
  } else if (zs_g_take(p, "return")) {
    int empty = zs_g_is(p, ";");
    if (empty ? p->result != 1
              : (p->result == 1 || !zs_g_match(p->result, zs_g_abs(zs_g_expr(p, 1))))) {
      zs_g_fail(p, "return type mismatch");
    }
    p->returned = 1;
    zs_g_need(p, ";");
  } else if (zs_g_take(p, "discard")) {
    zs_g_stage(p, 2);
    zs_g_need(p, ";");
  } else if (zs_g_is(p, "break continue")) {
    if (!p->loops && (!p->switches || zs_g_is(p, "continue"))) {
      zs_g_fail(p, "invalid loop control");
    }
    zs_g_next(p);
    zs_g_need(p, ";");
  } else if (!zs_g_take(p, ";")) {
    int q = zs_g_qual(p), t = zs_g_type(p, p->tok);
    int pos = p->tok;
    if (t) {
      t = zs_g_readtype(p);
      if (zs_g_is(p, "(")) {
        p->pos = pos;
        zs_g_next(p);
        t = 0;
      }
    }
    if (t) {
      zs_g_vars(p, t, zs_g_name(p), q, 0);
    } else {
      zs_g_expr(p, 1);
      zs_g_need(p, ";");
    }
  }
  p->depth--;
}

static inline void zs_g_function(zs_g_parser *p, int t, int name) {
  int i, k, idx = zs_g_add(p, name, t, -2), mark = p->count;
  zs_g_symbol *v = &p->symbols[idx];
  p->scope++;
  if (!zs_g_take(p, "void") && !zs_g_is(p, ")")) {
    do {
      int q = zs_g_qual(p), a = zs_g_readtype(p);
      if (v->arity >= 16) {
        zs_g_fail(p, "parameter limit exceeded");
        return;
      }
      if (zs_g_alpha(p->s[p->tok])) {
        int n = zs_g_name(p);
        a = zs_g_array(p, a);
        zs_g_add(p, n, q & 1 ? a : -a, 0);
      }
      v->args[v->arity++] = a;
    } while (zs_g_take(p, ","));
  }
  zs_g_need(p, ")");
  int proto = zs_g_take(p, ";");
  if (zs_g_named(p, name, "main") && (t != 1 || v->arity)) {
    zs_g_fail(p, "main must be void with no parameters");
  }
  for (i = 0; i < idx; i++) {
    zs_g_symbol *u = &p->symbols[i];
    if (u->owner != -2 || u->arity != v->arity || !zs_g_same(p, u->name, name)) {
      continue;
    }
    for (k = 0; k < v->arity; k++) {
      if (u->args[k] != v->args[k]) {
        break;
      }
    }
    if (k == v->arity && (u->type != t || (!proto && u->defined))) {
      zs_g_fail(p, "conflicting function");
    }
  }
  if (!proto) {
    v->defined = 1;
    if (*p->entry && zs_g_named(p, name, p->entry)) {
      if (t != 1 || v->arity) {
        zs_g_fail(p, "invalid entry signature");
      }
      p->found = 1;
    }
    p->result = t;
    p->returned = 0;
    zs_g_need(p, "{");
    zs_g_body(p);
    if (t != 1 && !p->returned) {
      zs_g_fail(p, "missing return");
    }
  }
  p->count = mark;
  p->scope--;
}

static inline void zs_g_global(zs_g_parser *p) {
  if (zs_g_take(p, ";")) {
    return;
  }
  if (zs_g_take(p, "precision")) {
    zs_g_need(p, "lowp mediump highp");
    zs_g_readtype(p);
    zs_g_need(p, ";");
    return;
  }
  int q = zs_g_qual(p);
  if ((q & 4) && zs_g_take(p, ";")) {
    return;
  }
  int st = zs_g_take(p, "struct"), t = zs_g_type(p, p->tok);
  if (st || !t) {
    int n = zs_g_name(p);
    zs_g_need(p, "{");
    if (p->bad) {
      return;
    }
    t = 400 + p->count;
    zs_g_add(p, n, t, -1);
    int start = p->count;
    do {
      zs_g_qual(p);
      int a = zs_g_readtype(p);
      zs_g_vars(p, a, zs_g_name(p), 0, t);
    } while (!p->bad && !zs_g_is(p, "}"));
    zs_g_need(p, "}");
    if (zs_g_take(p, ";")) {
      if (!st) {
        int i;
        for (i = start; i < p->count; i++) {
          p->symbols[i].owner = 0;
          if (q & 2) {
            p->symbols[i].type = zs_g_abs(p->symbols[i].type);
          }
        }
      }
      return;
    }
  } else {
    t = zs_g_readtype(p);
  }
  int name = zs_g_name(p);
  if (zs_g_take(p, "(")) {
    zs_g_function(p, t, name);
  } else {
    zs_g_vars(p, t, name, q, 0);
  }
}

static inline int zs_g_parse(const char *source, const char *stage, const char *entry,
                             char *error, int capacity) {
  zs_g_parser p = {0};
  p.s = source ? source : "";
  p.cap = capacity;
  p.error = error;
  if (error && capacity > 0) {
    error[0] = 0;
  }
  if (stage && *stage) {
    if (zs_g_equal(stage, "vertex")) {
      p.stage = 1;
    } else if (zs_g_equal(stage, "fragment")) {
      p.stage = 2;
    } else if (zs_g_equal(stage, "compute")) {
      p.stage = 3;
    } else if (zs_g_equal(stage, "geometry")) {
      p.stage = 4;
    } else if (zs_g_equal(stage, "tess_control")) {
      p.stage = 5;
    } else if (zs_g_equal(stage, "tess_evaluation")) {
      p.stage = 6;
    } else {
      return zs_g_fail(&p, "unknown shader stage");
    }
  }
  p.entry = entry && *entry ? entry : (p.stage ? "main" : "");
  zs_g_next(&p);
  if (!p.s[p.tok]) {
    return zs_g_fail(&p, "empty shader");
  }
  while (!p.bad && p.s[p.tok]) {
    zs_g_global(&p);
  }
  if (*p.entry && !p.found) {
    return zs_g_fail(&p, "missing entry definition");
  }
  return !p.bad;
}

/* Use the common macro expander with GLSL directives and no filesystem. */
#include "../cpp/preprocess.h"

static int zs_g_directive(Context *c, const char *word, const char *end,
                          const char *arg) {
  if (!*word) {
    return 0;
  }
  if (matches(word, end, "version")) {
    if (c->out.len || !isdigit((unsigned char)*arg)) {
      return fail(c, "unexpected #version", "");
    }
    const char *profile = arg;
    while (isdigit((unsigned char)*profile)) {
      profile++;
    }
    char version[] = "__VERSION__=000";
    if (profile - arg != 3) {
      return fail(c, "invalid shader version", "");
    }
    memcpy(version + sizeof version - 4, arg, 3);
    if (define_macro(c, version, 1)) {
      return -1;
    }
    profile = skip_space(profile);
    if (!strcmp(profile, "es") || !strncmp(arg, "100", 3)) {
      if (define_macro(c, "GL_ES=1", 1)) {
        return -1;
      }
    } else if (*profile && strcmp(profile, "core") &&
               strcmp(profile, "compatibility")) {
      return fail(c, "invalid shader profile: ", profile);
    }
  } else if (!matches(word, end, "line") && !matches(word, end, "pragma") &&
             !matches(word, end, "extension")) {
    return fail(c, "unknown GLSL directive: ", word);
  }
  if (append(c, &c->out, "#", 1) || append(c, &c->out, word, strlen(word)) ||
      append(c, &c->out, "\n", 1)) {
    return -1;
  }
  return 0;
}

static inline int zs_glsl(const char *source, const char *stage, const char *entry,
                          char *error, int capacity) {
  if (!source || !strchr(source, '#')) {
    return zs_g_parse(source, stage, entry, error, capacity);
  }
  Context c = {0};
  c.path = "<glsl>";
  c.line = 1;
  c.directive = zs_g_directive;
  c.error = error;
  c.error_size = capacity > 0 ? capacity : 0;
  if (error && capacity > 0) {
    *error = 0;
  }
  char *input = span(source, source + strlen(source)), *expanded = NULL;
  if (!input) {
    fail(&c, "out of memory", "");
    return 0;
  }
  const char *defines[] = {"__VERSION__=110"};
  int rc = preprocess(&c, input, defines, 1, &expanded);
  free(input);
  if (rc) {
    return 0;
  }
  int ok = zs_g_parse(expanded, stage, entry, error, capacity);
  free(expanded);
  return ok;
}
#endif
