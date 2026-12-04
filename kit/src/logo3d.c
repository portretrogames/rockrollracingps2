/*
 * logo3d.c — a logomarca da Retrogames em 3D (ver kit/logo3d.h).
 *
 * Como desenha (tudo na CPU, só float, sem malloc):
 *  - A logo é uma placa extrudada: a frente e as costas são a imagem (logo3d_tex), com espessura
 *    2 * ESP texels; a lateral nasce dos texels da borda da silhueta (logo3d_bordas, com a normal).
 *  - Frente/costas: mapeamento inverso. Para cada pixel da caixa da face na tela, acha onde o raio
 *    do olho corta o plano da face (uma divisão por pixel, termos lineares somados por coluna) e lê o
 *    texel. Só uma das duas faces fica virada para o olho em cada quadro.
 *  - Lateral: cada texel de borda vira uma coluna de pontos de -ESP a +ESP, projetados um a um. O
 *    número de pontos acompanha o tamanho da lateral na tela (de frente, quase nenhum).
 *  - Um z-buffer (w = (z + D) / D, menor = mais perto) resolve quem fica na frente.
 * Luz vinda de cima, à esquerda e da frente; a lateral fica mais escura que a face, como metal.
 */
#include "kit/logo3d.h"
#include "logo3d_dados.h"
#include <math.h>
#include <stdint.h>

#define ESP 7.0f                       /* meia espessura, em texels (a logo tem 82 de altura) */
#define DIST (2.2f * LOGO3D_TW)        /* distância do olho ao centro, em texels: perspectiva leve */
#define PI_F 3.14159265f

static float zb[KIT_LOGO3D_MAX_PX];

typedef struct { float x, y, z; } v3;

static inline float dot3(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static inline uint32_t tom(uint32_t rgb, float k) /* cor * k (k já com o nível), saturando */ {
  int r = (int)(((rgb >> 16) & 255) * k), g = (int)(((rgb >> 8) & 255) * k), b = (int)((rgb & 255) * k);
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  if (r < 0) r = 0;
  if (g < 0) g = 0;
  if (b < 0) b = 0;
  return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

/* mistura c sobre o pixel, a = 0..15 */
static inline uint32_t mistura15(uint32_t velho, uint32_t c, int a) {
  int b = 15 - a;
  uint32_t r = ((((c >> 16) & 255) * a + ((velho >> 16) & 255) * b) / 15);
  uint32_t g = ((((c >> 8) & 255) * a + ((velho >> 8) & 255) * b) / 15);
  uint32_t bl = (((c & 255) * a + (velho & 255) * b) / 15);
  return r << 16 | g << 8 | bl;
}

void kit_logo3d_animacao(int q, float *ay, float *ax) {
  if (q < 0) q = 0;
  if (q < KIT_LOGO3D_PARADA) {
    /* duas voltas, freando (saída cúbica): para de frente, com velocidade zero */
    float s = (float)q / KIT_LOGO3D_PARADA, r = 1.0f - s;
    *ay = 4.0f * PI_F * (1.0f - r * r * r);
    *ax = 0.30f * r * r + 0.08f * sinf((float)q * 0.021f);
  } else {
    float d = (float)(q - KIT_LOGO3D_PARADA), entra = d < 60.0f ? d / 60.0f : 1.0f;
    *ay = 0.22f * entra * entra * sinf(d * 0.025f);
    *ax = 0.08f * sinf((float)q * 0.021f);
  }
}

void kit_logo3d_desenha(uint32_t *px, int w, int h, float cx, float cy, float largura, float altura,
                        float ay, float ax, int nivel) {
  if (nivel <= 0 || w <= 0 || h <= 0 || w * h > KIT_LOGO3D_MAX_PX || largura <= 0 || altura <= 0) return;
  if (nivel > 256) nivel = 256;
  const float kx = largura / LOGO3D_TW, ky = altura / LOGO3D_TH, D = DIST;
  const float niv = (float)nivel / 256.0f;
  const float cya = cosf(ay), sya = sinf(ay), cxa = cosf(ax), sxa = sinf(ax);
  /* colunas da rotação (giro em y, depois inclinação em x): eixo u, eixo v e normal da placa */
  const v3 A = {cya, sya * sxa, -sya * cxa};
  const v3 B = {0.0f, cxa, sxa};
  const v3 N = {sya, -cya * sxa, cya * cxa};
  const v3 L = {-0.42f, -0.52f, -0.74f};  /* para a luz (o olho fica em z negativo) */
  const float u0 = LOGO3D_TW * 0.5f, v0 = LOGO3D_TH * 0.5f;

  /* caixa da logo inteira na tela, para limpar só ali o z-buffer */
  int bx0 = w, by0 = h, bx1 = -1, by1 = -1;
  float s_max = 0.0f;
  for (int i = 0; i < 8; i++) {
    float x = (i & 1) ? u0 : -u0, y = (i & 2) ? v0 : -v0, z = (i & 4) ? ESP : -ESP;
    float X = A.x * x + B.x * y + N.x * z, Y = A.y * x + B.y * y + N.y * z, Z = A.z * x + B.z * y + N.z * z;
    float s = D / (Z + D);
    if (s > s_max) s_max = s;
    int sx = (int)floorf(cx + X * s * kx), sy = (int)floorf(cy + Y * s * ky);
    if (sx < bx0) bx0 = sx;
    if (sx + 1 > bx1) bx1 = sx + 1;
    if (sy < by0) by0 = sy;
    if (sy + 1 > by1) by1 = sy + 1;
  }
  if (bx0 < 0) bx0 = 0;
  if (by0 < 0) by0 = 0;
  if (bx1 > w - 1) bx1 = w - 1;
  if (by1 > h - 1) by1 = h - 1;
  if (bx0 > bx1 || by0 > by1) return;
  for (int y = by0; y <= by1; y++)
    for (int x = bx0; x <= bx1; x++) zb[y * w + x] = 1e30f;

  /* ---- frente ou costas ---- */
  float zf = 0.0f;
  if (D * N.z - ESP > 0.5f) zf = -ESP;        /* frente virada para o olho */
  else if (-D * N.z - ESP > 0.5f) zf = ESP;   /* costas */
  if (zf != 0.0f) {
    v3 sai = zf < 0 ? (v3){-N.x, -N.y, -N.z} : N;
    float luz = dot3(sai, L);
    float k = (0.66f + 0.48f * (luz > 0 ? luz : 0)) * niv * (zf < 0 ? 1.0f : 0.80f);
    uint32_t cor[16];
    for (int i = 0; i < 16; i++) cor[i] = tom(logo3d_pal[i], k);
    /* caixa da face: os 4 cantos dela */
    int fx0 = w, fy0 = h, fx1 = -1, fy1 = -1;
    for (int i = 0; i < 4; i++) {
      float x = (i & 1) ? u0 : -u0, y = (i & 2) ? v0 : -v0;
      float X = A.x * x + B.x * y + N.x * zf, Y = A.y * x + B.y * y + N.y * zf, Z = A.z * x + B.z * y + N.z * zf;
      float s = D / (Z + D);
      int sx = (int)floorf(cx + X * s * kx), sy = (int)floorf(cy + Y * s * ky);
      if (sx < fx0) fx0 = sx;
      if (sx + 1 > fx1) fx1 = sx + 1;
      if (sy < fy0) fy0 = sy;
      if (sy + 1 > fy1) fy1 = sy + 1;
    }
    if (fx0 < bx0) fx0 = bx0;
    if (fy0 < by0) fy0 = by0;
    if (fx1 > bx1) fx1 = bx1;
    if (fy1 > by1) fy1 = by1;
    /* raio do pixel: Dir = (dx, dy, D); w = num / (N . Dir); u = -D A.z + w (A . Dir) */
    const float num = zf + N.z * D, au = -D * A.z, av = -D * B.z;
    const float ix = 1.0f / kx, iy = 1.0f / ky;
    for (int y = fy0; y <= fy1; y++) {
      float dy = ((float)y + 0.5f - cy) * iy, dx = ((float)fx0 + 0.5f - cx) * ix;
      float den = N.x * dx + N.y * dy + N.z * D;
      float ad = A.x * dx + A.y * dy + A.z * D;
      float bd = B.x * dx + B.y * dy + B.z * D;
      const float dden = N.x * ix, dad = A.x * ix, dbd = B.x * ix;
      uint32_t *linha = px + y * w;
      float *zl = zb + y * w;
      /* 0.10.0 (medido no PS2: 11 ms/quadro com uma divisão por pixel): a divisão só nas pontas de
         trechos de SPAN pixels; dentro do trecho u, v (16.16) e w andam em linha reta. A perspectiva é
         leve (DIST = 2,2 larguras), então o erro no meio de 16 pixels fica abaixo de 1/10 de texel. */
      enum { SPAN = 16 };
      for (int x = fx0; x <= fx1; x += SPAN) {
        int n = fx1 - x + 1;
        if (n > SPAN) n = SPAN;
        float den1 = den + dden * (float)n, ad1 = ad + dad * (float)n, bd1 = bd + dbd * (float)n;
        if (den > -1e-3f && den < 1e-3f) { den = den1, ad = ad1, bd = bd1; continue; }
        if (den1 > -1e-3f && den1 < 1e-3f) { den = den1, ad = ad1, bd = bd1; continue; }
        float w0 = num / den, w1 = num / den1;
        if (w0 <= 0.0f || w1 <= 0.0f) { den = den1, ad = ad1, bd = bd1; continue; }
        float uA = au + w0 * ad + u0, vA = av + w0 * bd + v0;
        float uB = au + w1 * ad1 + u0, vB = av + w1 * bd1 + v0;
        float inv = 1.0f / (float)n;
        int32_t ui = (int32_t)(uA * 65536.0f), vi = (int32_t)(vA * 65536.0f);
        int32_t dui = (int32_t)((uB - uA) * inv * 65536.0f), dvi = (int32_t)((vB - vA) * inv * 65536.0f);
        float wv = w0, dwv = (w1 - w0) * inv;
        uint32_t *lp = linha + x;
        float *zp = zl + x;
        for (int i = 0; i < n; i++, ui += dui, vi += dvi, wv += dwv) {
          uint32_t tu = (uint32_t)(ui >> 16), tv = (uint32_t)(vi >> 16);
          if (ui < 0 || vi < 0 || tu >= (uint32_t)LOGO3D_TW || tv >= (uint32_t)LOGO3D_TH) continue;
          uint8_t t = logo3d_tex[tv][tu];
          int a = t & 15;
          if (!a || wv >= zp[i]) continue;
          if (a == 15) lp[i] = cor[t >> 4];
          else lp[i] = mistura15(lp[i], cor[t >> 4], a);
          if (a >= 8) zp[i] = wv;
        }
        den = den1, ad = ad1, bd = bd1;
      }
    }
  }

  /* ---- lateral ---- */
  {
    /* quantos pontos por coluna: o comprimento da lateral na tela, com folga */
    float ext = 2.0f * ESP * s_max * (fabsf(N.x) * kx + fabsf(N.y) * ky);
    int k_pts = (int)(ext * 1.25f) + 2;
    if (k_pts > 48) k_pts = 48;
    const float passo = 2.0f * ESP / (float)(k_pts - 1);
    const v3 dz = {N.x * passo, N.y * passo, N.z * passo};
    const int grosso = (s_max * kx > 1.05f || s_max * ky > 1.05f); /* ampliada: ponto de 2 x 2 */
    for (int i = 0; i < LOGO3D_NBORDAS; i++) {
      const logo3d_borda_t *e = &logo3d_bordas[i];
      float x = (float)e->u + 0.5f - u0, y = (float)e->v + 0.5f - v0;
      float nx = e->nx * (1.0f / 127.0f), ny = e->ny * (1.0f / 127.0f);
      v3 n = {A.x * nx + B.x * ny, A.y * nx + B.y * ny, A.z * nx + B.z * ny};
      v3 p = {A.x * x + B.x * y, A.y * x + B.y * y, A.z * x + B.z * y};
      /* virada para o olho? (olho em (0, 0, -D)); um pouco de folga para não abrir furo na silhueta */
      v3 olho = {-p.x, -p.y, -D - p.z};
      float vis = dot3(n, olho);
      if (vis < -0.15f * sqrtf(dot3(olho, olho))) continue;
      float luz = dot3(n, L);
      uint32_t c = tom(logo3d_pal[e->cor], (0.28f + 0.62f * (luz > 0 ? luz : 0)) * 0.85f * niv);
      v3 q = {p.x - N.x * ESP, p.y - N.y * ESP, p.z - N.z * ESP};
      for (int k = 0; k < k_pts; k++, q.x += dz.x, q.y += dz.y, q.z += dz.z) {
        float wv = (q.z + D) / D, s = 1.0f / wv;
        int sx = (int)(cx + q.x * s * kx + 1024.0f) - 1024, sy = (int)(cy + q.y * s * ky + 1024.0f) - 1024;
        if (sx < bx0 || sy < by0 || sx > bx1 || sy > by1) continue;
        int o = sy * w + sx;
        if (wv < zb[o]) zb[o] = wv, px[o] = c;
        if (grosso) {
          if (sx + 1 <= bx1 && wv < zb[o + 1]) zb[o + 1] = wv, px[o + 1] = c;
          if (sy + 1 <= by1 && wv < zb[o + w]) zb[o + w] = wv, px[o + w] = c;
        }
      }
    }
  }
}

/* a proporção pública tem que bater com a textura gerada (gerar a logo de novo muda LOGO3D_TH) */
_Static_assert((int)(KIT_LOGO3D_PROPORCAO * LOGO3D_TW + 0.5f) == LOGO3D_TH,
               "KIT_LOGO3D_PROPORCAO (kit/logo3d.h) diferente de LOGO3D_TH / LOGO3D_TW (logo3d_dados.h)");
