#include "hobbit_door.h"
#include <Arduino.h>
#include <lvgl.h>
#include <math.h>
#include <esp_heap_caps.h>
#include "display.h"
#include "ui_theme.h"
#include "ui_config.h"

// The scene is drawn fresh each frame onto a full-screen canvas laid over the UI.
// Everything is placed relative to the door's centre and scaled by `s`, which is how
// we "walk in" through the doorway.
static const int W = 240, H = 280;
static const float CX = 120, CY = 112, R = 72;  // door centre and radius
static const uint8_t BRIGHT = SCREEN_BRIGHTNESS;

static lv_obj_t *canvas;      // hidden: only used as a target for drawing the caption
static void *buf;             // the frame we draw, sent straight to the panel
static lv_img_dsc_t *ui_shot; // picture of the real UI, for fading into / out of it

struct Frame {
  float open;        // 0 closed .. 1 fully open
  float scale;       // 1 = whole scene, larger = walking in
  uint8_t opa;       // canvas opacity over the UI
  int brightness;    // backlight, -1 = leave alone
  const char *text;  // caption under the door
  uint8_t text_opa;
  bool done;
};

static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static float ease_io(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
static float ease_in(float t) { t = clamp01(t); return t * t; }
static float ease_out(float t) { t = clamp01(t); return 1 - (1 - t) * (1 - t); }
static float span(uint32_t ms, uint32_t a, uint32_t b) { return clamp01((float)((int)ms - (int)a) / (b - a)); }

static Frame intro_at(uint32_t ms) {
  Frame f{};
  f.brightness = (int)(BRIGHT * ease_out(span(ms, 0, 450)));
  f.open = ease_io(span(ms, 650, 1450));
  f.scale = 1 + 3.2f * ease_in(span(ms, 1350, 2100));
  f.text = INTRO_CAPTION;
  f.text_opa = (uint8_t)(255 * (1 - span(ms, 1300, 1600)));
  f.opa = (uint8_t)(255 * (1 - span(ms, 2050, 2400)));
  f.done = ms >= 2400;
  return f;
}

static Frame outro_at(uint32_t ms) {
  Frame f{};
  f.opa = (uint8_t)(255 * span(ms, 0, 300));
  f.scale = 1 + 3.2f * (1 - ease_out(span(ms, 250, 1000)));
  f.open = 1 - ease_io(span(ms, 1000, 1750));
  f.text = OUTRO_CAPTION;
  f.text_opa = (uint8_t)(255 * span(ms, 1450, 1750));
  f.brightness = ms < 1950 ? -1 : (int)(BRIGHT * (1 - span(ms, 1950, 2400)));
  f.done = ms >= 2450;
  return f;
}

// ---------- drawing straight into the pixel buffer (fast, soft edges) ----------
static float g_s;
static lv_color_t *px;  // == buf
static float tx(float x) { return CX + (x - CX) * g_s; }
static float ty(float y) { return CY + (y - CY) * g_s; }

static inline void blend(int x, int y, lv_color_t c, uint8_t a) {
  if ((unsigned)x >= (unsigned)W || (unsigned)y >= (unsigned)H || a == 0) return;
  lv_color_t &d = px[y * W + x];
  d = a >= 255 ? c : lv_color_mix(c, d, a);
}

static void hspan(int y, float x0, float x1, lv_color_t c, uint8_t opa) {
  // Fills x0..x1 on row y, with partial coverage on the two end pixels
  if (y < 0 || y >= H || x1 <= x0) return;
  if (x0 < 0) x0 = 0;
  if (x1 > W) x1 = W;
  if (x1 <= x0) return;
  int i0 = (int)ceilf(x0), i1 = (int)floorf(x1);
  if (i0 > i1) {  // narrower than one pixel
    blend((int)x0, y, c, (uint8_t)(opa * (x1 - x0)));
    return;
  }
  if (i0 > 0) blend(i0 - 1, y, c, (uint8_t)(opa * (i0 - x0)));
  if (i1 < W) blend(i1, y, c, (uint8_t)(opa * (x1 - i1)));
  lv_color_t *row = px + y * W;
  if (opa >= 255) {
    for (int x = i0; x < i1; x++) row[x] = c;
  } else {
    for (int x = i0; x < i1; x++) row[x] = lv_color_mix(c, row[x], opa);
  }
}

// Ellipse in scene coordinates. Rows are sampled at their centres; the horizontal
// edges get partial coverage so curves look smooth.
static void fill_ellipse(float cx, float cy, float rx, float ry, lv_color_t c, uint8_t opa = 255) {
  float X = tx(cx), Y = ty(cy), RX = rx * g_s, RY = ry * g_s;
  if (RX < 0.3f || RY < 0.3f) return;
  int y0 = (int)floorf(Y - RY), y1 = (int)ceilf(Y + RY);
  if (y0 < 0) y0 = 0;
  if (y1 > H - 1) y1 = H - 1;
  for (int y = y0; y <= y1; y++) {
    float dy = (y + 0.5f - Y) / RY;
    float k = 1 - dy * dy;
    if (k <= 0) {
      // the very top/bottom row: a soft sliver
      float dy2 = (fabsf(y + 0.5f - Y) - 0.5f) / RY;
      if (dy2 < 1) hspan(y, X - RX * 0.25f, X + RX * 0.25f, c, (uint8_t)(opa * 0.4f));
      continue;
    }
    float hw = RX * sqrtf(k);
    hspan(y, X - hw, X + hw, c, opa);
  }
}

// Trapezoid with horizontal top and bottom edges (scene coordinates).
static void fill_trap(float ytop, float xl0, float xr0, float ybot, float xl1, float xr1, lv_color_t c) {
  float Y0 = ty(ytop), Y1 = ty(ybot);
  for (int y = (int)fmaxf(0, floorf(Y0)); y <= (int)fminf(H - 1, ceilf(Y1)); y++) {
    float t = (y + 0.5f - Y0) / (Y1 - Y0);
    if (t < 0 || t > 1) continue;
    hspan(y, tx(xl0 + (xl1 - xl0) * t), tx(xr0 + (xr1 - xr0) * t), c, 255);
  }
}

// Line with round-ish soft ends, drawn as overlapping soft dots.
static void seg(float x0, float y0, float x1, float y1, lv_color_t c, float w, uint8_t opa = 255) {
  float X0 = tx(x0), Y0 = ty(y0), X1 = tx(x1), Y1 = ty(y1);
  float r = fmaxf(0.6f, w * g_s / 2);
  float len = hypotf(X1 - X0, Y1 - Y0);
  int steps = (int)(len / fmaxf(0.7f, r * 0.7f)) + 1;
  float save = g_s;
  g_s = 1;  // draw the dots in screen coordinates
  for (int i = 0; i <= steps; i++) {
    float t = (float)i / steps;
    float x = X0 + (X1 - X0) * t, y = Y0 + (Y1 - Y0) * t;
    // tx/ty are identity at g_s == 1 only around the centre, so map back explicitly
    fill_ellipse(CX + (x - CX), CY + (y - CY), r, r, c, opa);
  }
  g_s = save;
}

// Lamplight: a soft glow from amber at the rim to pale gold in the middle, in small steps
static const int GLOW_STEPS = 9;
static float glow_r(int i) { return R * (0.95f - i * 0.085f); }
static lv_color_t glow_c(int i) {
  return lv_color_mix(DOOR_GLOW_CENTRE, DOOR_GLOW_EDGE, (uint8_t)(255 * i / (GLOW_STEPS - 1)));
}

static lv_color_t *bg_cache;  // everything but the door, at scale 1 (reused while it swings)

static void draw_background() {
  // Far enough in, the lamplight fills the screen: skip what it hides.
  // (Farthest screen corner from the door centre is ~205 px away.)
  const float FAR = 206;
  if (R * g_s >= FAR) {
    lv_color_t c = DOOR_HALL;
    for (int i = 0; i < GLOW_STEPS; i++) {
      if (glow_r(i) * g_s >= FAR) c = glow_c(i);
    }
    for (int i = 0; i < W * H; i++) px[i] = c;
    goto inside;
  }
  {
  // Sky
  lv_color_t sky_top = DOOR_SKY_TOP, sky_bot = DOOR_SKY_BOTTOM;
  for (int y = 0; y < H; y++) {
    lv_color_t c = lv_color_mix(sky_bot, sky_top, (uint8_t)(255 * y / H));
    lv_color_t *row = px + y * W;
    for (int x = 0; x < W; x++) row[x] = c;
  }

  // The hill rises well above the door: only a strip of sky shows at the top.
  // Darker rim along the crest, then the main slope, lighter further down.
  fill_ellipse(CX, CY + 380, 362, 490, DOOR_HILL_RIM);
  fill_ellipse(CX, CY + 384, 352, 478, DOOR_HILL);
  fill_ellipse(CX, CY + 430, 330, 420, DOOR_HILL_LIGHT);
  // Grass tufts along the crest
  for (int i = 0; i < 11; i++) {
    float x = 8 + i * 22.4f;
    float dx = (x - CX) / 362;
    float y = CY + 380 - 490 * sqrtf(fmaxf(0, 1 - dx * dx)) + 2;
    seg(x, y, x - 3, y - 6, DOOR_HILL_RIM, 2);
    seg(x + 4, y, x + 5, y - 7, DOOR_HILL_RIM, 2);
  }

  // Stone path down from the door, widening toward us
  fill_trap(CY + R + 8, CX - 26, CX + 26, H + 40, CX - 80, CX + 80, DOOR_PATH);
  for (int i = 0; i < 4; i++) {  // flagstone joints
    float t = 0.18f + i * 0.22f;
    float y = CY + R + 8 + t * (H + 32 - CY - R);
    float hw = 26 + t * 54;
    seg(CX - hw + 3, y, CX + hw - 3, y, DOOR_PATH_JOINTS, 1.5f);
  }

  // Bushes either side of the doorstep
  fill_ellipse(CX - 92, CY + 74, 26, 18, DOOR_EARTH);
  fill_ellipse(CX - 96, CY + 70, 19, 13, DOOR_HILL_RIM);
  fill_ellipse(CX + 92, CY + 74, 26, 18, DOOR_EARTH);
  fill_ellipse(CX + 96, CY + 70, 19, 13, DOOR_HILL_RIM);

  // Flowers on the hillside
  static const float flowers[][2] = {{18, 60}, {222, 52}, {14, 120}, {226, 116}, {22, 232}, {218, 236},
                                     {60, 252}, {180, 252}};
  for (int i = 0; i < 8; i++) {
    lv_color_t c = i % 3 == 0 ? DOOR_FLOWER_1 : i % 3 == 1 ? DOOR_FLOWER_2 : DOOR_FLOWER_3;
    fill_ellipse(flowers[i][0], flowers[i][1], 3.2f, 3.2f, c);
    fill_ellipse(flowers[i][0], flowers[i][1], 1.2f, 1.2f, DOOR_FLOWER_CENTRE);
  }

  // The door is dug into the hill: a shadowed earth ring around the stonework,
  // with turf hanging over the top of it
  fill_ellipse(CX, CY + 2, R + 22, R + 21, DOOR_EARTH);
  for (int i = 0; i < 9; i++) {
    float a = (float)M_PI * (1.12f + i * 0.095f);  // across the top of the arch
    float x = CX + cosf(a) * (R + 19), y = CY + sinf(a) * (R + 19);
    seg(x, y, x + cosf(a) * 7 - 2, y + sinf(a) * 7, DOOR_HILL, 2.4f);
  }

  // Stone door surround, with joints, and the oak frame inside it
  fill_ellipse(CX, CY, R + 15, R + 15, DOOR_STONE);
  for (int i = 0; i < 14; i++) {
    float a = i * 2 * (float)M_PI / 14;
    seg(CX + cosf(a) * (R + 7), CY + sinf(a) * (R + 7), CX + cosf(a) * (R + 14), CY + sinf(a) * (R + 14),
        DOOR_STONE_JOINTS, 1.5f);
  }
  fill_ellipse(CX, CY, R + 6, R + 6, DOOR_FRAME);
  fill_ellipse(CX, CY, R, R, DOOR_HALL);
  }
inside:
  // Inside: a warm, lamplit hall
  for (int i = 0; i < GLOW_STEPS; i++) {
    float r = glow_r(i);
    if (r * g_s >= 206) continue;  // already the screen fill
    fill_ellipse(CX, CY + 3 + i * 0.8f, r, r, glow_c(i));
  }
}

static void draw_scene(const Frame &f) {
  g_s = f.scale;
  px = (lv_color_t *)buf;
  if (f.scale == 1.0f) {
    if (!bg_cache) {
      bg_cache = (lv_color_t *)heap_caps_malloc(W * H * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
      if (bg_cache) {
        draw_background();
        memcpy(bg_cache, px, W * H * sizeof(lv_color_t));
      }
    } else {
      memcpy(px, bg_cache, W * H * sizeof(lv_color_t));
    }
    if (!bg_cache) draw_background();
  } else {
    draw_background();
  }

  // The door: hinged on the left; as it swings open we see it edge-on, narrower
  float a = R * cosf(f.open * (float)M_PI / 2 * 1.02f);
  if (a > 0.8f) {
    float dcx = CX - R + a;
    float shade = f.open;  // turns away from the light as it opens
    lv_color_t green = lv_color_mix(DOOR_GREEN_SHADE, DOOR_GREEN, (uint8_t)(255 * shade * 0.6f));
    lv_color_t green_lit = lv_color_mix(DOOR_GREEN_LIT_SHADE, DOOR_GREEN_LIT, (uint8_t)(255 * shade * 0.6f));
    // door thickness, seen as it turns
    if (f.open > 0.02f) fill_ellipse(dcx + 4 * f.open, CY, a, R - 1, DOOR_EDGE);
    fill_ellipse(dcx, CY, a, R, green);
    fill_ellipse(dcx - a * 0.04f, CY - R * 0.04f, a * 0.88f, R * 0.88f, green_lit);
    // planks
    for (int i = -3; i <= 3; i++) {
      float fx = i / 4.0f;
      float x = dcx + fx * a * 0.88f;
      float yext = R * 0.88f * sqrtf(fmaxf(0, 1 - fx * fx)) * 0.94f;
      seg(x, CY - yext, x, CY + yext, DOOR_PLANKS, 1.2f, 160);
    }
    // brass knob, in the very middle as hobbit doors have it
    float kw = 8 * (a / R) + 1.5f;
    fill_ellipse(dcx, CY, kw, 8, DOOR_KNOB_SHADOW);
    fill_ellipse(dcx - kw * 0.12f, CY - 1.2f, kw * 0.72f, 6, DOOR_KNOB);
    fill_ellipse(dcx - kw * 0.3f, CY - 3.2f, kw * 0.28f, 1.8f, DOOR_KNOB_SHINE);
  }
  lv_obj_invalidate(canvas);

  // Caption on the grass below the door
  if (f.text && f.text_opa > 0 && g_s < 1.6f) {
    lv_draw_label_dsc_t ld;
    lv_draw_label_dsc_init(&ld);
    ld.font = &lv_font_montserrat_20;
    ld.color = DOOR_CAPTION;
    ld.opa = f.text_opa;
    ld.align = LV_TEXT_ALIGN_CENTER;
    lv_draw_label_dsc_t sh = ld;  // soft shadow so it reads over the path
    sh.color = DOOR_CAPTION_SHADOW;
    sh.opa = f.text_opa / 2;
    lv_canvas_draw_text(canvas, 1, (lv_coord_t)lroundf(ty(CY + R + 26)) + 1, W, &sh, f.text);
    lv_canvas_draw_text(canvas, 0, (lv_coord_t)lroundf(ty(CY + R + 26)), W, &ld, f.text);
  }


  // Fade with the real UI underneath
  if (f.opa < 255 && ui_shot) {
    const lv_color_t *u = (const lv_color_t *)ui_shot->data;
    for (int i = 0; i < W * H; i++) px[i] = lv_color_mix(px[i], u[i], f.opa);
  }
}

static bool open_canvas() {
  if (canvas) return true;
  size_t bytes = LV_CANVAS_BUF_SIZE_TRUE_COLOR(W, H);
  // Fast internal RAM if there's room, otherwise PSRAM
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > bytes + 48 * 1024) {
    buf = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  if (!buf) buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!buf) {
    Serial.println("[door] no memory for the animation");
    return false;
  }
  canvas = lv_canvas_create(lv_scr_act());
  lv_canvas_set_buffer(canvas, buf, W, H, LV_IMG_CF_TRUE_COLOR);
  lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
  ui_shot = lv_snapshot_take(lv_scr_act(), LV_IMG_CF_TRUE_COLOR);  // canvas is hidden, so not in it
  return true;
}

static void close_canvas() {
  if (!canvas) return;
  lv_obj_del(canvas);
  canvas = nullptr;
  if (bg_cache) {
    heap_caps_free(bg_cache);
    bg_cache = nullptr;
  }
  if (ui_shot) {
    lv_snapshot_free(ui_shot);
    ui_shot = nullptr;
  }
  heap_caps_free(buf);
  buf = nullptr;
}

static void play(Frame (*at)(uint32_t)) {
  display_take_over();
  if (!open_canvas()) return;
  uint32_t start = millis(), frames = 0;
  for (;;) {
    uint32_t ms = millis() - start;
    Frame f = at(ms);
    draw_scene(f);
    // While only the door moves, send just the door area
    static Frame prev;
    bool door_only = frames > 0 && f.scale == 1.0f && prev.scale == 1.0f && f.opa == 255 &&
                     prev.opa == 255 && f.text_opa == prev.text_opa;
    if (door_only) {
      const int x0 = (int)(CX - R - 8), y0 = (int)(CY - R - 8), bw = (int)(2 * R + 16), bh = (int)(2 * R + 16);
      for (int y = y0; y < y0 + bh; y++) display_push(x0, y, bw, 1, (const uint16_t *)buf + y * W + x0);
    } else {
      display_push(0, 0, W, H, (const uint16_t *)buf);
    }
    prev = f;
    if (f.brightness >= 0) display_set_brightness((uint8_t)f.brightness);
    frames++;
    if (f.done) break;
  }
  uint32_t took = millis() - start;
  Serial.printf("[door] %u frames in %u ms (%.0f fps)\n", (unsigned)frames, (unsigned)took,
                frames * 1000.0f / took);
}

void door_intro_play() {
  if (SHOW_INTRO) play(intro_at);
  close_canvas();
  lv_obj_invalidate(lv_scr_act());  // hand the screen back to LVGL
  lv_refr_now(nullptr);
  display_set_brightness(BRIGHT);
}

void door_outro_play() {
  if (SHOW_OUTRO) play(outro_at);
  display_set_brightness(0);
  close_canvas();
}

void door_debug_frame(bool outro, uint32_t ms) {
  if (!open_canvas()) return;
  Frame f = outro ? outro_at(ms) : intro_at(ms);
  draw_scene(f);
  lv_obj_clear_flag(canvas, LV_OBJ_FLAG_HIDDEN);  // so the "shot" command sees it
  lv_obj_move_foreground(canvas);
  lv_obj_invalidate(canvas);
  lv_refr_now(nullptr);
}

void door_debug_clear() {
  close_canvas();
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
}
