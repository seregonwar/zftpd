/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_screen.c
 * @brief Picture drawn by the CPU over a background animated by the GPU
 *
 * Text and panels change twice a second: the CPU composes them in main memory,
 * because reading video memory back for blending is very slow, and copies them
 * to a texture.  The GPU lays that texture over the moving waves at every
 * frame (assets/ps3/screen.fcg).
 *
 * A console may refuse what the emulator accepts, and a stuck GPU cannot be
 * recovered from here.  So PS3_SIMPLE_MARK exists while the first GPU frame is
 * on its way: when it is still there at the next start, the CPU draws a still
 * background too and the GPU only shows the frames.
 */

#include "ps3_screen.h"
#include "ftp_config.h"

#include <errno.h>
#include <io/pad.h>
#include <malloc.h>
#include <math.h>
#include <rsx/rsx.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/systime.h>
#include <sysutil/video.h>

#define HOST_SIZE (1024U * 1024U)
#define COMMAND_SIZE (512U * 1024U)

/* A new version tries the GPU background again. */
#define PS3_SIMPLE_MARK "/dev_hdd0/zftpd-simple-" RELEASE_VERSION
#define LOG_MAX (64 * 1024)
#define FLIP_TIMEOUT_US 3000000U

#define EMBED(name, file)                                                      \
  __asm__(".section .rodata\n.balign 8\n" #name ":\n.incbin \"" file           \
          "\"\n.previous\n");                                                  \
  extern const uint8_t name[] __asm__(#name)

EMBED(ps3_font, "assets/ps3/font.bin");
EMBED(ps3_logo, "assets/ps3/logo.bin");
EMBED(ps3_vertex_shader, "screen.vpo");
EMBED(ps3_fragment_shader, "screen.fpo");

#define FONT_CELL 64
#define FONT_EM 46
#define FONT_GLYPHS 101
#define LOGO_SIDE 128
#define QR_MARGIN 4

static gcmContextData *g_context = NULL;
static u32 g_frame[2];     /* offsets of the frames in video memory */
static u32 *g_pixels[2];   /* the same frames, for the CPU */
static int g_simple = 0;   /* no shaders: see PS3_SIMPLE_MARK */
static u32 g_shader;       /* offset of the fragment program */
static u32 g_depth;        /* unused, but a surface must have one */
static u32 *g_texture[2];  /* video memory: the picture on screen, the next one */
static u32 *g_canvas;      /* main memory: the picture being drawn, with its
                              colours already multiplied by alpha */
static int g_shown = 0;    /* texture in use */
static int g_back = 0;     /* frame to draw into */
static int g_width;
static int g_height;
static float g_light = 0.0f;
static float g_light_target = 1.0f;

void ps3_log(const char *format, ...) {
  struct stat st;
  int full = (stat(PS3_LOG_PATH, &st) == 0) && (st.st_size > LOG_MAX);
  FILE *file = fopen(PS3_LOG_PATH, full ? "w" : "a");
  if (file == NULL) return;
  fprintf(file, "%6u ms  ", (unsigned)((u64)sysGetSystemTime() / 1000U % 1000000U));
  va_list args;
  va_start(args, format);
  (void)vfprintf(file, format, args);
  va_end(args);
  fputc('\n', file);
  (void)fclose(file);
}

static int sx(int x) { return x * g_width / SCREEN_W; }
static int sy(int y) { return y * g_height / SCREEN_H; }

static void blend(u32 *pixel, uint32_t color, int alpha) {
  u32 under = *pixel;
  u32 a = (u32)alpha + ((u32)alpha >> 7); /* 0..256 */
  color |= 0xFF000000U;
  u32 rb = ((under & 0xFF00FFU) * (256U - a) + (color & 0xFF00FFU) * a) >> 8;
  u32 ag = ((under >> 8) & 0xFF00FFU) * (256U - a) + ((color >> 8) & 0xFF00FFU) * a;
  *pixel = (rb & 0xFF00FFU) | (ag & 0xFF00FF00U);
}

static u32 *video_memory(u32 size, u32 *offset) {
  u32 *memory = rsxMemalign(128, size);
  if ((memory == NULL) || (rsxAddressToOffset(memory, offset) != 0)) return NULL;
  return memory;
}

/* Not memcpy(): it may use dcbz, which faults on uncached video memory. */
static void upload(void) {
  const u64 *from = (const u64 *)(const void *)g_canvas;
  volatile u64 *to = (volatile u64 *)(void *)g_texture[g_shown ^ 1];
  size_t count = (size_t)g_width * (size_t)g_height / 2U;
  for (size_t i = 0; i < count; i++) to[i] = from[i];
  g_shown ^= 1;
}

/* The picture over a still version of the background, into the hidden frame. */
static void paint_simple(void) {
  static const int stops[3][3] = {{8, 92, 116}, {8, 60, 122}, {5, 19, 52}};
  g_back ^= 1;
  volatile u32 *to = g_pixels[g_back];
  const u32 *from = g_canvas;
  int light = (int)(g_light_target * 256.0f);
  for (int y = 0; y < g_height; y++) {
    int at = y * 512 / g_height, part = at >> 8, mix = at & 255, back[3];
    for (int i = 0; i < 3; i++) {
      back[i] = (stops[part][i] * (256 - mix) + stops[part + 1][i] * mix) >> 8;
    }
    for (int x = 0; x < g_width; x++) {
      u32 over = *from++;
      int under = 255 - (int)(over >> 24);
      u32 r = (u32)(((int)((over >> 16) & 255U) + back[0] * under / 255) * light) >> 8;
      u32 g = (u32)(((int)((over >> 8) & 255U) + back[1] * under / 255) * light) >> 8;
      u32 b = (u32)(((int)(over & 255U) + back[2] * under / 255) * light) >> 8;
      *to++ = (r << 16) | (g << 8) | b;
    }
  }
}

static void show_frame(void) {
  (void)gcmSetFlip(g_context, (u8)g_back);
  rsxFlushBuffer(g_context);
  gcmSetWaitFlip(g_context);
}

/* @return 0 once the last frame is on screen, -1 when the GPU is stuck. */
static int wait_flip(const char *what) {
  u32 waited = 0;
  while ((gcmGetFlipStatus() != 0U) && (waited < FLIP_TIMEOUT_US)) {
    usleep(1000);
    waited += 1000U;
  }
  gcmControlRegister *gpu = gcmGetControlRegister();
  int done = gcmGetFlipStatus() == 0U;
  ps3_log("%s: %s after %u ms, put %08x get %08x", what,
          done ? "shown" : "STUCK", (unsigned)(waited / 1000U),
          (unsigned)gpu->put, (unsigned)gpu->get);
  return done ? 0 : -1;
}

static void set_target(void) {
  gcmSurface surface;
  memset(&surface, 0, sizeof(surface));
  surface.colorFormat = GCM_SURFACE_X8R8G8B8;
  surface.colorTarget = GCM_SURFACE_TARGET_0;
  for (int i = 0; i < 4; i++) {
    surface.colorLocation[i] = GCM_LOCATION_RSX;
    surface.colorPitch[i] = 64;
  }
  surface.colorOffset[0] = g_frame[g_back];
  surface.colorPitch[0] = (u32)g_width * 4U;
  surface.depthFormat = GCM_SURFACE_ZETA_Z24S8;
  surface.depthLocation = GCM_LOCATION_RSX;
  surface.depthOffset = g_depth;
  surface.depthPitch = (u32)g_width * 4U;
  surface.type = GCM_SURFACE_TYPE_LINEAR;
  surface.antiAlias = GCM_SURFACE_CENTER_1;
  surface.width = (u16)g_width;
  surface.height = (u16)g_height;
  rsxSetSurface(g_context, &surface);

  f32 half_w = (f32)g_width * 0.5f, half_h = (f32)g_height * 0.5f;
  f32 scale[4] = {half_w, -half_h, 0.5f, 0.0f};
  f32 offset[4] = {half_w, half_h, 0.5f, 0.0f};
  rsxSetViewport(g_context, 0, 0, (u16)g_width, (u16)g_height, 0.0f, 1.0f, scale, offset);
  rsxSetScissor(g_context, 0, 0, (u16)g_width, (u16)g_height);
  rsxSetColorMask(g_context, GCM_COLOR_MASK_B | GCM_COLOR_MASK_G | GCM_COLOR_MASK_R |
                                 GCM_COLOR_MASK_A);
  rsxSetColorMaskMrt(g_context, 0);
  rsxSetDepthTestEnable(g_context, GCM_FALSE);
  rsxSetDepthWriteEnable(g_context, 0);
  rsxSetBlendEnable(g_context, GCM_FALSE);
  rsxSetCullFaceEnable(g_context, GCM_FALSE);
  rsxSetUserClipPlaneControl(g_context, GCM_USER_CLIP_PLANE_DISABLE,
                             GCM_USER_CLIP_PLANE_DISABLE, GCM_USER_CLIP_PLANE_DISABLE,
                             GCM_USER_CLIP_PLANE_DISABLE, GCM_USER_CLIP_PLANE_DISABLE,
                             GCM_USER_CLIP_PLANE_DISABLE);
}

static void set_picture(void) {
  gcmTexture texture;
  memset(&texture, 0, sizeof(texture));
  texture.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN;
  texture.mipmap = 1;
  texture.dimension = GCM_TEXTURE_DIMS_2D;
  texture.cubemap = GCM_FALSE;
  texture.remap = (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT) |
                  (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT) |
                  (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT) |
                  (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT) |
                  (GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT) |
                  (GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_G_SHIFT) |
                  (GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_R_SHIFT) |
                  (GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_A_SHIFT);
  texture.width = (u16)g_width;
  texture.height = (u16)g_height;
  texture.depth = 1;
  texture.location = GCM_LOCATION_RSX;
  texture.pitch = (u32)g_width * 4U;
  (void)rsxAddressToOffset(g_texture[g_shown], &texture.offset);
  rsxInvalidateTextureCache(g_context, GCM_INVALIDATE_TEXTURE);
  rsxLoadTexture(g_context, 0, &texture);
  rsxTextureControl(g_context, 0, GCM_TRUE, 0 << 8, 12 << 8, GCM_TEXTURE_MAX_ANISO_1);
  rsxTextureFilter(g_context, 0, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST,
                   GCM_TEXTURE_CONVOLUTION_QUINCUNX);
  rsxTextureWrapMode(g_context, 0, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
                     GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

/* Draw one frame and ask the console to show it. */
static void draw_frame(void) {
  if (g_simple != 0) {
    show_frame();
    return;
  }
  static u64 start = 0;
  u64 now = (u64)sysGetSystemTime(); /* microseconds */
  if (start == 0U) start = now;
  /* The angles repeat: keep them small, floats lose precision otherwise. */
  float t = (float)((now - start) % 1000000000ULL) / 1000000.0f;
  g_light += (g_light_target - g_light) * 0.06f;

  set_target();
  set_picture();
  rsxVertexProgram *vertex = (rsxVertexProgram *)(uintptr_t)ps3_vertex_shader;
  rsxFragmentProgram *fragment = (rsxFragmentProgram *)(uintptr_t)ps3_fragment_shader;
  void *code = NULL;
  u32 size = 0;
  rsxVertexProgramGetUCode(vertex, &code, &size);
  rsxLoadVertexProgram(g_context, vertex, code);
  rsxLoadFragmentProgramLocation(g_context, fragment, g_shader, GCM_LOCATION_RSX);

  rsxDrawVertexBegin(g_context, GCM_TYPE_TRIANGLE_STRIP);
  for (int i = 0; i < 4; i++) {
    float u = (float)(i & 1), v = (float)(i >> 1);
    float uv[2] = {u, v};
    float wave[4] = {u * 5.2f + t * 0.31f, u * 8.9f - t * 0.23f, u * 4.1f - t * 0.27f,
                     u * 7.3f + t * 0.19f};
    float light[2] = {g_light, 1.0f};
    float position[4] = {u * 2.0f - 1.0f, 1.0f - v * 2.0f, 0.0f, 1.0f};
    rsxDrawVertex2f(g_context, GCM_VERTEX_ATTRIB_TEX0, uv);
    rsxDrawVertex4f(g_context, GCM_VERTEX_ATTRIB_TEX1, wave);
    rsxDrawVertex2f(g_context, GCM_VERTEX_ATTRIB_TEX2, light);
    rsxDrawVertex4f(g_context, GCM_VERTEX_ATTRIB_POS, position);
  }
  rsxDrawVertexEnd(g_context);

  show_frame();
  g_back ^= 1;
}

static int failed(const char *step, int code) {
  ps3_log("FAILED %s: %08x", step, (unsigned)code);
  return -1;
}

int ps3_screen_open(void) {
  ps3_log("--- zftpd " RELEASE_VERSION);
  /* First, and whatever happens to the display: buttons must work. */
  int rc = ioPadInit(7);
  ps3_log("controller: %08x", (unsigned)rc);

  videoState state;
  videoResolution resolution;
  memset(&state, 0, sizeof(state));
  rc = videoGetState(0, 0, &state);
  /* The output may still be changing mode when a program starts. */
  for (int i = 0; (i < 40) && ((rc != 0) || (state.state != 0U)); i++) {
    usleep(50000);
    rc = videoGetState(0, 0, &state);
  }
  ps3_log("video: %08x state %u resolution %u aspect %u", (unsigned)rc,
          (unsigned)state.state, (unsigned)state.displayMode.resolution,
          (unsigned)state.displayMode.aspect);
  if (rc != 0) return failed("videoGetState", rc);
  rc = videoGetResolution(state.displayMode.resolution, &resolution);
  if (rc != 0) return failed("videoGetResolution", rc);

  void *host = memalign(HOST_SIZE, HOST_SIZE);
  if (host == NULL) return failed("memalign", errno);
  gcmContextData *context = NULL;
  rc = rsxInit(&context, COMMAND_SIZE, HOST_SIZE, host);
  if (rc != 0) {
    free(host);
    return failed("rsxInit", rc);
  }

  g_width = resolution.width;
  g_height = resolution.height;
  u32 pitch = (u32)g_width * 4U;
  u32 size = pitch * (u32)g_height;
  videoConfiguration config;
  memset(&config, 0, sizeof(config));
  config.resolution = state.displayMode.resolution;
  config.format = VIDEO_BUFFER_FORMAT_XRGB;
  config.aspect = state.displayMode.aspect;
  config.pitch = pitch;

  g_canvas = calloc(1, size);
  if (g_canvas == NULL) return failed("calloc", errno);
  rc = videoConfigure(0, &config, NULL, 0);
  if (rc != 0) return failed("videoConfigure", rc);

  gcmSetFlipMode(GCM_FLIP_VSYNC);
  for (u32 i = 0; i < 2U; i++) {
    u32 unused = 0;
    g_texture[i] = video_memory(size, &unused);
    g_pixels[i] = video_memory(size, &g_frame[i]);
    if ((g_texture[i] == NULL) || (g_pixels[i] == NULL)) {
      return failed("video memory", (int)i);
    }
    rc = gcmSetDisplayBuffer((u8)i, g_frame[i], pitch, (u32)g_width, (u32)g_height);
    if (rc != 0) return failed("gcmSetDisplayBuffer", rc);
  }
  if (video_memory(size, &g_depth) == NULL) return failed("depth memory", 0);
  ps3_log("display ready: %dx%d", g_width, g_height);

  /* The plain background, without shaders. */
  g_context = context;
  paint_simple();
  gcmResetFlipStatus();
  show_frame();
  if (wait_flip("plain frame") != 0) {
    g_context = NULL;
    return -1;
  }

  struct stat mark;
  g_simple = stat(PS3_SIMPLE_MARK, &mark) == 0;
  if (g_simple != 0) {
    ps3_log("simple mode: the GPU background did not work last time");
    return 0;
  }

  void *code = NULL;
  u32 code_size = 0;
  rsxFragmentProgramGetUCode((rsxFragmentProgram *)(uintptr_t)ps3_fragment_shader,
                             &code, &code_size);
  u32 *shader = video_memory(code_size, &g_shader);
  if (shader == NULL) return failed("shader memory", 0);
  for (u32 i = 0; i < code_size / 4U; i++) {
    ((volatile u32 *)shader)[i] = ((const u32 *)code)[i];
  }

  FILE *file = fopen(PS3_SIMPLE_MARK, "w");
  if (file != NULL) (void)fclose(file);
  upload();
  g_back ^= 1;
  gcmResetFlipStatus();
  draw_frame();
  if (wait_flip("GPU frame") != 0) {
    g_context = NULL;
    return PS3_SCREEN_STUCK;
  }
  (void)remove(PS3_SIMPLE_MARK);
  return 0;
}

int ps3_screen_ready(void) {
  static unsigned frames = 0;
  static u64 last = 0;
  if (g_context == NULL) return 0;
  u64 now = (u64)sysGetSystemTime();
  if (gcmGetFlipStatus() != 0U) {
    if ((last != 0U) && (now - last > FLIP_TIMEOUT_US)) {
      (void)wait_flip("later frame");
      last = 0; /* log it once */
    }
    return 0;
  }
  last = now;
  if (++frames == 100U) ps3_log("100 frames shown");
  gcmResetFlipStatus();
  draw_frame();
  return 1;
}

void ps3_screen_begin(void) {
  memset(g_canvas, 0, (size_t)g_width * (size_t)g_height * 4U);
}

void ps3_screen_end(int dimmed) {
  g_light_target = (dimmed != 0) ? 0.22f : 1.0f;
  /* The GPU may still be reading the other texture. */
  for (u32 i = 0; (i < FLIP_TIMEOUT_US / 500U) && (gcmGetFlipStatus() != 0U); i++) {
    usleep(500);
  }
  if (g_simple != 0) {
    paint_simple();
  } else {
    upload();
  }
}

void ps3_screen_close(void) {
  if (g_context == NULL) return;
  gcmSetWaitFlip(g_context);
  rsxFinish(g_context, 1);
  g_context = NULL;
}

unsigned ps3_screen_buttons(void) {
  static unsigned held[MAX_PORT_NUM];
  unsigned pressed = 0;
  padInfo info;
  if (ioPadGetInfo(&info) != 0) return 0;
  for (u32 port = 0; port < MAX_PORT_NUM; port++) {
    padData data;
    if (info.status[port] == 0U) {
      held[port] = 0;
      continue;
    }
    /* A length of 0 means that nothing changed. */
    if ((ioPadGetData(port, &data) != 0) || (data.len == 0)) continue;
    unsigned now = data.button[3];
    pressed |= now & ~held[port];
    held[port] = now;
  }
  return pressed;
}

/*===========================================================================*
 * SHAPES, TEXT AND PICTURES
 *===========================================================================*/

void ps3_draw_rect(int x, int y, int w, int h, int radius, uint32_t color,
                   int alpha) {
  int x0 = sx(x), x1 = sx(x + w), y0 = sy(y), y1 = sy(y + h);
  float rx = (float)sx(radius), ry = (float)sy(radius);
  for (int py = (y0 < 0) ? 0 : y0; (py < y1) && (py < g_height); py++) {
    /* Distance into a rounded corner, as a fraction of the radius. */
    float cy = 0.0f;
    if ((float)(py - y0) < ry) cy = (ry - ((float)(py - y0) + 0.5f)) / ry;
    if ((float)(y1 - py) <= ry) cy = (ry - ((float)(y1 - py) - 0.5f)) / ry;
    float inset = (cy > 0.0f) ? rx * (1.0f - sqrtf(1.0f - cy * cy)) : 0.0f;
    int whole = (int)inset;
    int edge = (int)((float)alpha * (1.0f - (inset - (float)whole)));
    u32 *row = &g_canvas[py * g_width];
    int from = x0 + whole, to = x1 - 1 - whole;
    if ((from > to) || (from < 0) || (to >= g_width)) continue;
    blend(&row[from], color, edge);
    if (to > from) blend(&row[to], color, edge);
    for (int px = from + 1; px < to; px++) blend(&row[px], color, alpha);
  }
}

static int glyph_edge(int glyph) {
  return (ps3_font[glyph * 2] << 8) | ps3_font[glyph * 2 + 1];
}

static int glyph_index(char c) {
  int glyph = (int)(unsigned char)c - 32;
  return ((glyph < 0) || (glyph >= FONT_GLYPHS)) ? '?' - 32 : glyph;
}

/* Interpolated sample at (u, v), in 1/256 of a pixel. */
static int sample(const uint8_t *plane, int stride, int step, int w, int h, int u,
                  int v) {
  int x = u >> 8, y = v >> 8, fx = u & 255, fy = v & 255;
  int x2 = (x + 1 < w) ? x + 1 : x, y2 = (y + 1 < h) ? y + 1 : y;
  const uint8_t *top = plane + y * stride, *low = plane + y2 * stride;
  int a = top[x * step] * (256 - fx) + top[x2 * step] * fx;
  int b = low[x * step] * (256 - fx) + low[x2 * step] * fx;
  return (a * (256 - fy) + b * fy) >> 16;
}

int ps3_text_width(int size, const char *text) {
  int width = 0;
  for (; *text != '\0'; text++) {
    int glyph = glyph_index(*text);
    width += glyph_edge(glyph + 1) - glyph_edge(glyph) - 2;
  }
  return width * size / FONT_EM;
}

int ps3_draw_text(int x, int y, int size, uint32_t color, const char *text) {
  int stride = glyph_edge(FONT_GLYPHS);
  const uint8_t *atlas = ps3_font + (FONT_GLYPHS + 1) * 2;
  int tall = sy(size * FONT_CELL / FONT_EM), top = sy(y);
  int advance = 0; /* in font pixels */
  for (const char *p = text; *p != '\0'; p++) {
    int glyph = glyph_index(*p);
    int edge = glyph_edge(glyph), cell = glyph_edge(glyph + 1) - edge;
    int left = sx(x * FONT_EM + advance * size) / FONT_EM;
    int wide = sx(cell * size) / FONT_EM;
    advance += cell - 2;
    if ((wide <= 0) || (tall <= 0) || (left < 0) || (left + wide > g_width) ||
        (top < 0) || (top + tall > g_height)) {
      continue;
    }
    int du = cell * 256 / wide, dv = FONT_CELL * 256 / tall;
    for (int py = 0; py < tall; py++) {
      u32 *row = &g_canvas[(top + py) * g_width + left];
      for (int px = 0; px < wide; px++) {
        /* Four samples for each pixel keep small text smooth. */
        int u = px * du + du / 4, v = py * dv + dv / 4;
        int cover = sample(atlas + edge, stride, 1, cell, FONT_CELL, u, v) +
                    sample(atlas + edge, stride, 1, cell, FONT_CELL, u + du / 2, v) +
                    sample(atlas + edge, stride, 1, cell, FONT_CELL, u, v + dv / 2) +
                    sample(atlas + edge, stride, 1, cell, FONT_CELL, u + du / 2, v + dv / 2);
        if (cover > 3) blend(&row[px], color, cover / 4);
      }
    }
  }
  return ps3_text_width(size, text);
}

void ps3_draw_logo(int x, int y, int size) {
  int wide = sx(size), tall = sy(size), stride = LOGO_SIDE * 4;
  for (int py = 0; py < tall; py++) {
    u32 *row = &g_canvas[(sy(y) + py) * g_width + sx(x)];
    for (int px = 0; px < wide; px++) {
      int u = px * LOGO_SIDE * 256 / wide, v = py * LOGO_SIDE * 256 / tall;
      int c[4];
      for (int i = 0; i < 4; i++) {
        c[i] = sample(ps3_logo + i, stride, 4, LOGO_SIDE, LOGO_SIDE, u, v);
      }
      blend(&row[px], (uint32_t)((c[0] << 16) | (c[1] << 8) | c[2]), c[3]);
    }
  }
}

void ps3_draw_qr(int x, int y, int size, const uint8_t *code, int side) {
  /* Whole pixels for each module, so that every phone can read the code. */
  int modules = side + 2 * QR_MARGIN;
  int mx = sx(size) / modules, my = sy(size) / modules;
  int left = sx(x) + (sx(size) - mx * modules) / 2;
  int top = sy(y) + (sy(size) - my * modules) / 2;
  for (int py = 0; py < my * modules; py++) {
    int row = py / my - QR_MARGIN;
    for (int px = 0; px < mx * modules; px++) {
      int col = px / mx - QR_MARGIN;
      int dark = (row >= 0) && (row < side) && (col >= 0) && (col < side) &&
                 (code[row * side + col] != 0U);
      g_canvas[(top + py) * g_width + left + px] = (dark != 0) ? 0xFF081C42 : 0xFFFFFFFF;
    }
  }
}
