// Gran Turismo Crankset — Univega-inspired mechanical watchface.
// OG Pebble Time (basalt 144x168) primary; emery (200x228) scaled.
// See SPEC.md. Phase 2: weather + sunrise/sunset from the Pebble app's
// built-in weather plugin (via PKJS/AppMessage), auto light/dark theme
// with manual override in settings, last known values persisted.
#include <pebble.h>

static Window *s_window;
static Layer *s_canvas;
static struct tm s_time;
static GPoint s_crank_points[4];
static GPathInfo s_crank_info = {.num_points = 4, .points = s_crank_points};
static GPath *s_crank_path = NULL;

static const char *MONTHS[] = {"JAN","FEB","MAR","APR","MAY","JUN",
                               "JUL","AUG","SEP","OCT","NOV","DEC"};

// Persisted state: settings + last known weather/sun (stale beats blank).
#define PERSIST_KEY 1
#define PERSIST_SETTINGS_KEY 2
#define FLICK_REVERT_MS 3500

typedef struct {
  int32_t theme_mode;    // 0 auto, 1 light, 2 dark
  int32_t temperature;
  int32_t condition;     // enum below
  int32_t sunrise_min;   // local minutes since midnight
  int32_t sunset_min;
  bool weather_valid;
  bool sun_valid;
} State;
static State s_state;

enum {
  FLICK_OFF = 0,
  FLICK_BOTH = 1,
  FLICK_BATTERY_ONLY = 2,
  FLICK_STEPS_ONLY = 3
};

enum {
  PORTHOLE_MINUTES = 0,
  PORTHOLE_BATTERY = 1,
  PORTHOLE_STEPS = 2
};

typedef struct {
  bool show_date;
  bool show_weather;
  int32_t flick_mode;    // FLICK_*
} ComplicationSettings;
static ComplicationSettings s_cfg;

static int s_porthole_mode = PORTHOLE_MINUTES;
static AppTimer *s_flick_timer = NULL;
static bool s_accel_sub = false;
static int s_battery_pct = 100;
static bool s_is_charging = false;

enum {
  COND_UNKNOWN = 0, COND_SUN, COND_PARTLY, COND_CLOUDY,
  COND_RAIN, COND_SNOW, COND_RAIN_SNOW, COND_STORM
};

static void load_state(void) {
  s_state = (State){.theme_mode = 0, .temperature = 0,
                    .condition = COND_UNKNOWN,
                    .sunrise_min = 6 * 60, .sunset_min = 19 * 60,
                    .weather_valid = false, .sun_valid = false};
  if (persist_exists(PERSIST_KEY) &&
      persist_get_size(PERSIST_KEY) == (int)sizeof(s_state)) {
    persist_read_data(PERSIST_KEY, &s_state, sizeof(s_state));
  }
  if (s_state.theme_mode < 0 || s_state.theme_mode > 2) s_state.theme_mode = 0;
  if (s_state.condition < COND_UNKNOWN || s_state.condition > COND_STORM) {
    s_state.condition = COND_UNKNOWN;
  }
  if (s_state.sunrise_min < 0 || s_state.sunrise_min > 1439 ||
      s_state.sunset_min < 0 || s_state.sunset_min > 1439) {
    s_state.sun_valid = false;
    s_state.sunrise_min = 6 * 60;
    s_state.sunset_min = 19 * 60;
  }
  s_cfg = (ComplicationSettings){
    .show_date = true, .show_weather = true, .flick_mode = FLICK_BOTH};
  if (persist_exists(PERSIST_SETTINGS_KEY) &&
      persist_get_size(PERSIST_SETTINGS_KEY) == (int)sizeof(s_cfg)) {
    persist_read_data(PERSIST_SETTINGS_KEY, &s_cfg, sizeof(s_cfg));
  }
  if (s_cfg.flick_mode < FLICK_OFF || s_cfg.flick_mode > FLICK_STEPS_ONLY) {
    s_cfg.flick_mode = FLICK_BOTH;
  }
}

static void save_state(void) {
  persist_write_data(PERSIST_KEY, &s_state, sizeof(s_state));
}

static void save_cfg(void) {
  persist_write_data(PERSIST_SETTINGS_KEY, &s_cfg, sizeof(s_cfg));
}

static int get_today_steps(void) {
  HealthMetric metric = HealthMetricStepCount;
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(metric, start, end);
  if (mask & HealthServiceAccessibilityMaskAvailable) {
    int steps = (int)health_service_sum_today(metric);
    return steps < 0 ? 0 : steps;
  }
  return 0;
}

static bool is_dark(void) {
  if (s_state.theme_mode == 1) return false;
  if (s_state.theme_mode == 2) return true;
  int now_min = s_time.tm_hour * 60 + s_time.tm_min;
  if (s_state.sun_valid) {
    return !(now_min >= s_state.sunrise_min && now_min < s_state.sunset_min);
  }
  return !(s_time.tm_hour >= 6 && s_time.tm_hour < 19);
}

// ---- scaling: design space is OG Time 144x168 ----
static int s_w, s_h;
static int SX(int x) { return x * s_w / 144; }
static int SY(int y) { return y * s_h / 168; }
static int SR(int r) { return r * s_h / 168; }
static int SW(int w) { int v = w * s_h / 168; return v < 1 ? 1 : v; }

// point at angle (degrees, 0 = up, clockwise) and radius from center
static GPoint polar(GPoint c, int radius, int angle_deg) {
  int32_t a = DEG_TO_TRIGANGLE(angle_deg);
  return GPoint(c.x + (sin_lookup(a) * radius) / TRIG_MAX_RATIO,
                c.y - (cos_lookup(a) * radius) / TRIG_MAX_RATIO);
}

typedef struct {
  GColor bg, ring, teeth, crank, stub, text, script, footer, hub, hub_text,
         pedal, pedal_line, accent, sun_stroke;
} Palette;

static Palette palette(bool dark) {
  if (!dark) {  // A2 Bright Teal
    return (Palette){
      .bg = GColorFromHEX(0x00AAAA), .ring = GColorFromHEX(0x005555),
      .teeth = GColorBlack, .crank = GColorBlack,
      .stub = GColorFromHEX(0x005555), .text = GColorBlack,
      .script = GColorBlack, .footer = GColorBlack,
      .hub = GColorFromHEX(0xFFFFAA), .hub_text = GColorBlack,
      .pedal = GColorFromHEX(0xFF5500), .pedal_line = GColorBlack,
      .accent = GColorFromHEX(0xFFFF55), .sun_stroke = GColorBlack};
  }
  // C Night
  return (Palette){
    .bg = GColorBlack, .ring = GColorFromHEX(0x00AAAA),
    .teeth = GColorFromHEX(0xAAAAAA), .crank = GColorFromHEX(0xFFFFAA),
    .stub = GColorFromHEX(0x555555), .text = GColorFromHEX(0xFFFFAA),
    .script = GColorFromHEX(0xAAAAAA), .footer = GColorFromHEX(0xFF5500),
    .hub = GColorFromHEX(0xFFFFAA), .hub_text = GColorBlack,
    .pedal = GColorFromHEX(0xFF5500), .pedal_line = GColorFromHEX(0xAAAAAA),
    .accent = GColorFromHEX(0xFFAA55), .sun_stroke = GColorFromHEX(0xFFAA55)};
}

static void draw_text_centered(GContext *ctx, const char *text, GFont font,
                               GColor color, int cx, int cy, int w, int h) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font,
                     GRect(cx - w / 2, cy - h / 2, w, h),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

static void draw_wrapped_chain(GContext *ctx, GPoint center, GPoint porthole,
                               Palette p) {
  // Common outer tangent for R1=47, R2=18, D=70: acos((47-18)/70) ~= 66 deg.
  const int ang_r = 114;  // 180 - 66
  const int ang_l = 246;  // 180 + 66
  const int r1 = SR(47);
  const int r2 = SR(18);
  GPoint t1_l = polar(center, r1, ang_l);
  GPoint t2_l = polar(porthole, r2, ang_l);
  GPoint t1_r = polar(center, r1, ang_r);
  GPoint t2_r = polar(porthole, r2, ang_r);

  // Pass 1: continuous roller-chain body (tangents + lower cog wrap).
  graphics_context_set_stroke_color(ctx, p.teeth);
  graphics_context_set_stroke_width(ctx, SW(4));
  graphics_draw_line(ctx, t1_l, t2_l);
  graphics_draw_line(ctx, t1_r, t2_r);
  GPoint prev = polar(porthole, r2, ang_r);
  for (int deg = ang_r + 6; deg <= ang_l; deg += 6) {
    GPoint next = polar(porthole, r2, deg);
    graphics_draw_line(ctx, prev, next);
    prev = next;
  }

  // Pass 2: evenly spaced roller pins punched through chain links.
  int pin_r = SW(1);
  graphics_context_set_fill_color(ctx, p.bg);
  for (int i = 0; i < 10; i++) {
    graphics_fill_circle(
        ctx,
        GPoint(t1_l.x + (t2_l.x - t1_l.x) * i / 10,
               t1_l.y + (t2_l.y - t1_l.y) * i / 10),
        pin_r);
    graphics_fill_circle(
        ctx,
        GPoint(t1_r.x + (t2_r.x - t1_r.x) * i / 10,
               t1_r.y + (t2_r.y - t1_r.y) * i / 10),
        pin_r);
  }
  for (int i = 0; i < 8; i++) {
    int deg = ang_r + ((ang_l - ang_r) * i) / 7;
    graphics_fill_circle(ctx, polar(porthole, r2, deg), pin_r);
  }
}

static void draw_mini_cloud(GContext *ctx, int cx, int cy, GColor col,
                            bool outline, GColor out_col) {
  if (outline) {
    int pad = SW(1);
    graphics_context_set_fill_color(ctx, out_col);
    graphics_fill_circle(ctx, GPoint(cx - SR(4), cy + SR(1)), SR(4) + pad);
    graphics_fill_circle(ctx, GPoint(cx, cy - SR(2)), SR(5) + pad);
    graphics_fill_circle(ctx, GPoint(cx + SR(4), cy + SR(1)), SR(4) + pad);
    graphics_fill_rect(ctx,
                       GRect(cx - SR(5) - pad, cy + SR(1) - pad,
                             SR(11) + pad * 2, SR(4) + pad * 2),
                       0, GCornerNone);
  }
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_circle(ctx, GPoint(cx - SR(4), cy + SR(1)), SR(4));
  graphics_fill_circle(ctx, GPoint(cx, cy - SR(2)), SR(5));
  graphics_fill_circle(ctx, GPoint(cx + SR(4), cy + SR(1)), SR(4));
  graphics_fill_rect(ctx, GRect(cx - SR(5), cy + SR(1), SR(11), SR(4)),
                     0, GCornerNone);
}

static void draw_weather_icon(GContext *ctx, GPoint wc, int cond,
                              bool dark, Palette p, bool emery) {
  GColor sun_col = dark ? GColorChromeYellow : GColorYellow;
  GColor cloud_col = GColorWhite;
  GColor rain_col = dark ? GColorCeleste : GColorOxfordBlue;
  GColor bolt_col = GColorYellow;
  int snow_r = emery ? 2 : 1;

  switch (cond) {
    case COND_SUN: {
      // 4 detached cardinal rays + subtle diagonals (Pebblescope style).
      if (!dark) {
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, SW(2) + 1);
        for (int i = 0; i < 4; i++) {
          graphics_draw_line(ctx, polar(wc, SR(6), i * 90),
                             polar(wc, SR(9), i * 90));
        }
        graphics_context_set_stroke_color(ctx, sun_col);
        graphics_context_set_stroke_width(ctx, SW(1));
        for (int i = 0; i < 4; i++) {
          graphics_draw_line(ctx, polar(wc, SR(6), i * 90),
                             polar(wc, SR(9), i * 90));
        }
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, SW(1));
        for (int i = 0; i < 4; i++) {
          graphics_draw_line(ctx, polar(wc, SR(6), i * 90 + 45),
                             polar(wc, SR(7), i * 90 + 45));
        }
      } else {
        graphics_context_set_stroke_color(ctx, sun_col);
        graphics_context_set_stroke_width(ctx, SW(2));
        for (int i = 0; i < 4; i++) {
          graphics_draw_line(ctx, polar(wc, SR(6), i * 90),
                             polar(wc, SR(9), i * 90));
        }
        graphics_context_set_stroke_width(ctx, SW(1));
        for (int i = 0; i < 4; i++) {
          graphics_draw_line(ctx, polar(wc, SR(6), i * 90 + 45),
                             polar(wc, SR(7), i * 90 + 45));
        }
      }
      graphics_context_set_fill_color(ctx, sun_col);
      graphics_fill_circle(ctx, wc, SR(4));
      if (!dark) {
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, SW(1));
        graphics_draw_circle(ctx, wc, SR(4));
      }
      break;
    }
    case COND_PARTLY: {
      // Sun peeking top-right behind white cloud (Pebblescope layout).
      GPoint sun_c = GPoint(wc.x + SR(4), wc.y - SR(4));
      graphics_context_set_fill_color(ctx, sun_col);
      graphics_fill_circle(ctx, sun_c, SR(4));
      if (!dark) {
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, SW(1));
        graphics_draw_circle(ctx, sun_c, SR(4));
      }
      draw_mini_cloud(ctx, wc.x - SR(2), wc.y + SR(1),
                      cloud_col, !dark, p.ring);
      break;
    }
    case COND_CLOUDY:
      draw_mini_cloud(ctx, wc.x, wc.y + SR(1), cloud_col, !dark, p.ring);
      break;
    case COND_RAIN: {
      draw_mini_cloud(ctx, wc.x, wc.y - SR(2), cloud_col, !dark, p.ring);
      graphics_context_set_stroke_color(ctx, rain_col);
      graphics_context_set_stroke_width(ctx, SW(2));
      for (int i = -1; i <= 1; i++) {
        int x = wc.x + i * SR(4);
        graphics_draw_line(ctx, GPoint(x, wc.y + SR(6)),
                           GPoint(x - SR(2), wc.y + SR(10)));
      }
      break;
    }
    case COND_SNOW: {
      draw_mini_cloud(ctx, wc.x, wc.y - SR(2), cloud_col, !dark, p.ring);
      for (int i = -1; i <= 1; i++) {
        GPoint sp = GPoint(wc.x + i * SR(4), wc.y + SR(8));
        if (!dark) {
          graphics_context_set_fill_color(ctx, p.ring);
          graphics_fill_circle(ctx, sp, snow_r + 1);
        }
        graphics_context_set_fill_color(ctx, cloud_col);
        graphics_fill_circle(ctx, sp, snow_r);
      }
      break;
    }
    case COND_STORM: {
      draw_mini_cloud(ctx, wc.x, wc.y - SR(2), cloud_col, !dark, p.ring);
      GPoint b0 = GPoint(wc.x + SR(1), wc.y + SR(4));
      GPoint b1 = GPoint(wc.x - SR(2), wc.y + SR(7));
      GPoint b2 = GPoint(wc.x + SR(1), wc.y + SR(11));
      if (!dark) {
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, SW(2) + 1);
        graphics_draw_line(ctx, b0, b1);
        graphics_draw_line(ctx, b1, b2);
        graphics_context_set_stroke_color(ctx, bolt_col);
        graphics_context_set_stroke_width(ctx, SW(1));
        graphics_draw_line(ctx, b0, b1);
        graphics_draw_line(ctx, b1, b2);
      } else {
        graphics_context_set_stroke_color(ctx, bolt_col);
        graphics_context_set_stroke_width(ctx, SW(2));
        graphics_draw_line(ctx, b0, b1);
        graphics_draw_line(ctx, b1, b2);
      }
      break;
    }
    case COND_RAIN_SNOW: {
      draw_mini_cloud(ctx, wc.x, wc.y - SR(2), cloud_col, !dark, p.ring);
      graphics_context_set_stroke_color(ctx, rain_col);
      graphics_context_set_stroke_width(ctx, SW(2));
      graphics_draw_line(ctx, GPoint(wc.x - SR(5), wc.y + SR(6)),
                         GPoint(wc.x - SR(7), wc.y + SR(10)));
      graphics_draw_line(ctx, GPoint(wc.x + SR(4), wc.y + SR(6)),
                         GPoint(wc.x + SR(2), wc.y + SR(10)));
      GPoint s1 = GPoint(wc.x - SR(1), wc.y + SR(8));
      GPoint s2 = GPoint(wc.x + SR(6), wc.y + SR(8));
      if (!dark) {
        graphics_context_set_fill_color(ctx, p.ring);
        graphics_fill_circle(ctx, s1, snow_r + 1);
        graphics_fill_circle(ctx, s2, snow_r + 1);
      }
      graphics_context_set_fill_color(ctx, cloud_col);
      graphics_fill_circle(ctx, s1, snow_r);
      graphics_fill_circle(ctx, s2, snow_r);
      break;
    }
    default:
      break;
  }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  if (bounds.size.w <= 0 || bounds.size.h <= 0) return;
  s_w = bounds.size.w;
  s_h = bounds.size.h;
  bool emery = s_w > 160;

  bool dark = is_dark();
  Palette p = palette(dark);

  GPoint center = GPoint(s_w / 2, SY(64));
  GPoint porthole = GPoint(s_w / 2, center.y + SR(70));

  // background
  graphics_context_set_fill_color(ctx, p.bg);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // outer chainring band
  graphics_context_set_fill_color(ctx, p.ring);
  graphics_fill_circle(ctx, center, SR(44));
  graphics_context_set_fill_color(ctx, p.bg);
  graphics_fill_circle(ctx, center, SR(38));

  // inner triple ring, dashed (drawn before spider so lightening holes stay clean)
  graphics_context_set_stroke_color(ctx, p.ring);
  graphics_context_set_stroke_width(ctx, SW(3));
  for (int i = 0; i < 36; i += 2) {
    graphics_draw_line(ctx, polar(center, SR(33), i * 10),
                       polar(center, SR(33), i * 10 + 6));
  }

  // five-arm spider (behind hub, over inner triple ring)
  graphics_context_set_stroke_color(ctx, p.ring);
  graphics_context_set_stroke_width(ctx, SW(11));
  for (int i = 0; i < 5; i++) {
    int angle = i * 72 + 36;
    graphics_draw_line(ctx, center, polar(center, SR(40), angle));
  }
  // spider lightening holes (unclipped circles)
  graphics_context_set_fill_color(ctx, p.bg);
  for (int i = 0; i < 5; i++) {
    int angle = i * 72 + 36;
    graphics_fill_circle(ctx, polar(center, SR(31), angle), SR(4));
  }

  // 60 chainring teeth, one per minute; every 5th longer
  graphics_context_set_stroke_color(ctx, p.teeth);
  graphics_context_set_stroke_width(ctx, SW(2));
  for (int i = 0; i < 60; i++) {
    int inner = (i % 5 == 0) ? 43 : 45;
    graphics_draw_line(ctx, polar(center, SR(inner), i * 6),
                       polar(center, SR(49), i * 6));
  }

  // minute cog base (15 teeth exposed above, meshed under wrapped chain below)
  graphics_context_set_stroke_color(ctx, p.teeth);
  graphics_context_set_stroke_width(ctx, SW(2));
  for (int i = 0; i < 15; i++) {
    graphics_draw_line(ctx, polar(porthole, SR(16), i * 24),
                       polar(porthole, SR(20), i * 24));
  }
  // machined cog body ring mirroring main chainring band
  graphics_context_set_fill_color(ctx, p.ring);
  graphics_fill_circle(ctx, porthole, SR(17));
  graphics_context_set_stroke_color(ctx, p.teeth);
  graphics_context_set_stroke_width(ctx, SW(1));
  graphics_draw_circle(ctx, porthole, SR(17));

  // continuous roller chain wrapped tangentially from chainring around cog bottom
  draw_wrapped_chain(ctx, center, porthole, p);

  // bold framed cream minute porthole (orange rim during wrist-flick peek)
  bool peeking = (s_porthole_mode != PORTHOLE_MINUTES);
  graphics_context_set_fill_color(ctx, p.hub);
  graphics_fill_circle(ctx, porthole, SR(15));
  graphics_context_set_stroke_color(ctx, peeking ? p.pedal : p.hub_text);
  graphics_context_set_stroke_width(ctx, SW(2));
  graphics_draw_circle(ctx, porthole, SR(15));

  GFont small_font = fonts_get_system_font(
      emery ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD);
  GFont day_font = fonts_get_system_font(
      emery ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);

  if (s_porthole_mode == PORTHOLE_BATTERY) {
    bool low_bat = (s_battery_pct <= 20);
    GColor frame_col = low_bat ? GColorRed : p.hub_text;
    GColor fill_col = low_bat ? GColorRed :
                      (s_is_charging ? GColorChromeYellow : p.ring);
    int bw = SR(10);
    int bh = SR(5);
    int bx = porthole.x - bw / 2 - 1;
    int by = porthole.y - SR(6) - bh / 2;
    graphics_context_set_stroke_color(ctx, frame_col);
    graphics_context_set_stroke_width(ctx, SW(1));
    graphics_draw_rect(ctx, GRect(bx, by, bw, bh));
    graphics_context_set_fill_color(ctx, frame_col);
    graphics_fill_rect(ctx, GRect(bx + bw, by + (bh - SR(3)) / 2,
                                  SW(1), SR(3)), 0, GCornerNone);
    int max_fill = bw - SW(1) * 2;
    int fill_w = (s_battery_pct * max_fill + 50) / 100;
    if (fill_w < 1 && s_battery_pct > 0) fill_w = 1;
    if (fill_w > max_fill) fill_w = max_fill;
    if (fill_w > 0 && bh - SW(1) * 2 > 0) {
      graphics_context_set_fill_color(ctx, fill_col);
      graphics_fill_rect(ctx, GRect(bx + SW(1), by + SW(1),
                                    fill_w, bh - SW(1) * 2), 0, GCornerNone);
    }
    char bat_str[8];
    snprintf(bat_str, sizeof(bat_str), "%d%%", s_battery_pct);
    draw_text_centered(ctx, bat_str, small_font, frame_col,
                       porthole.x, porthole.y + SR(3), SR(30),
                       emery ? 22 : 18);
  } else if (s_porthole_mode == PORTHOLE_STEPS) {
    graphics_context_set_fill_color(ctx, p.ring);
    graphics_fill_rect(ctx, GRect(porthole.x - SR(3), porthole.y - SR(7),
                                  SR(3), SR(4)), 1, GCornersAll);
    graphics_fill_rect(ctx, GRect(porthole.x + SR(1), porthole.y - SR(5),
                                  SR(3), SR(4)), 1, GCornersAll);
    int steps = get_today_steps();
    char step_str[12];
    if (steps >= 10000) {
      snprintf(step_str, sizeof(step_str), "%dk", steps / 1000);
    } else if (steps >= 1000) {
      snprintf(step_str, sizeof(step_str), "%d.%dk",
               steps / 1000, (steps % 1000) / 100);
    } else {
      snprintf(step_str, sizeof(step_str), "%d", steps);
    }
    draw_text_centered(ctx, step_str, small_font, p.hub_text,
                       porthole.x, porthole.y + SR(3), SR(30),
                       emery ? 22 : 18);
  } else {
    char min_str[4];
    snprintf(min_str, sizeof(min_str), "%02d", s_time.tm_min);
    GFont min_font = fonts_get_system_font(
        emery ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_24_BOLD);
    draw_text_centered(ctx, min_str, min_font, p.hub_text,
                       porthole.x, porthole.y - SY(2), SR(30),
                       emery ? 34 : 28);
  }

  // driveside crank arm & pedal (outboard, in front of chain and chainring)
  int minute_angle = s_time.tm_min * 6;

  // opposite crank stub (subtle recessed counter-arm)
  graphics_context_set_stroke_color(ctx, p.stub);
  graphics_context_set_stroke_width(ctx, SW(6));
  graphics_draw_line(ctx, center,
                     polar(center, SR(31), minute_angle + 180));

  // crank arm: tapered polygon
  GPoint tip = polar(center, SR(46), minute_angle);
  int32_t a = DEG_TO_TRIGANGLE(minute_angle);
  int px = (cos_lookup(a) * SR(7)) / TRIG_MAX_RATIO;   // perpendicular
  int py = (sin_lookup(a) * SR(7)) / TRIG_MAX_RATIO;
  int tx = (cos_lookup(a) * SR(4)) / TRIG_MAX_RATIO;
  int ty = (sin_lookup(a) * SR(4)) / TRIG_MAX_RATIO;
  s_crank_points[0] = GPoint(center.x - px, center.y - py);
  s_crank_points[1] = GPoint(tip.x - tx, tip.y - ty);
  s_crank_points[2] = GPoint(tip.x + tx, tip.y + ty);
  s_crank_points[3] = GPoint(center.x + px, center.y + py);
  if (s_crank_path) {
    graphics_context_set_fill_color(ctx, p.crank);
    gpath_draw_filled(ctx, s_crank_path);
  }

  // pedal at crank tip, always level, with crisp cage bars
  GPoint pedal_c = polar(center, SR(46), minute_angle);
  GRect pedal = GRect(pedal_c.x - SR(13), pedal_c.y - SR(5), SR(26), SR(10));
  graphics_context_set_fill_color(ctx, p.pedal);
  graphics_fill_rect(ctx, pedal, SR(3), GCornersAll);
  graphics_context_set_stroke_color(ctx, p.pedal_line);
  graphics_context_set_stroke_width(ctx, SW(1));
  graphics_draw_round_rect(ctx, pedal, SR(3));
  graphics_context_set_stroke_color(ctx, GColorBlack);
  for (int i = -1; i <= 1; i++) {
    int x = pedal_c.x + i * SR(7);
    graphics_draw_line(ctx, GPoint(x, pedal.origin.y + SW(1)),
                       GPoint(x, pedal.origin.y + pedal.size.h - SW(1) - 1));
  }

  // hour hub with five chainring bolts aligned to spider arms
  graphics_context_set_fill_color(ctx, p.hub);
  graphics_fill_circle(ctx, center, SR(24));
  graphics_context_set_stroke_color(ctx, p.hub_text);
  graphics_context_set_stroke_width(ctx, SW(2));
  graphics_draw_circle(ctx, center, SR(24));
  graphics_context_set_fill_color(ctx, p.ring);
  for (int i = 0; i < 5; i++) {
    graphics_fill_circle(ctx, polar(center, SR(19), i * 72 + 36), SR(2));
  }
  // Always 12-hour format (Clay's choice, 2026-12-30).
  int hour = s_time.tm_hour % 12;
  if (hour == 0) hour = 12;
  char hour_str[4];
  snprintf(hour_str, sizeof(hour_str), "%d", hour);
  GFont hour_font = fonts_get_system_font(
      emery ? FONT_KEY_BITHAM_42_BOLD : FONT_KEY_BITHAM_30_BLACK);
  draw_text_centered(ctx, hour_str, hour_font, p.hub_text,
                     center.x, center.y - SY(2), SR(44), emery ? 48 : 36);

  // curved UNIVEGA script along the top of the chainring (optical spacing)
  const char *script = "UNIVEGA";
  static const int script_angles[7] = {-39, -25, -12, 0, 13, 27, 40};
  GFont script_font = fonts_get_system_font(
      emery ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD);
  for (int i = 0; i < 7; i++) {
    GPoint pos = polar(center, SR(54), script_angles[i]);
    char letter[2] = {script[i], '\0'};
    draw_text_centered(ctx, letter, script_font, p.script,
                       pos.x, pos.y - SY(1), SR(16), emery ? 22 : 18);
  }

  // date bottom-left: month over day (toggleable)
  if (s_cfg.show_date) {
    int mon = (s_time.tm_mon >= 0 && s_time.tm_mon < 12) ? s_time.tm_mon : 0;
    draw_text_centered(ctx, MONTHS[mon], small_font,
                       dark ? p.ring : p.text, SX(24), SY(125), SX(46),
                       emery ? 22 : 18);
    char day_str[4];
    snprintf(day_str, sizeof(day_str), "%d", s_time.tm_mday);
    draw_text_centered(ctx, day_str, day_font, p.text,
                       SX(24), SY(141), SX(46), emery ? 30 : 24);
  }

  // weather bottom-right: Pebblescope-style condition icon over temperature.
  // Toggleable; hidden until the first reading arrives; last known persists.
  if (s_cfg.show_weather && s_state.weather_valid) {
    GPoint wc = GPoint(SX(120), SY(121));
    draw_weather_icon(ctx, wc, (int)s_state.condition, dark, p, emery);
    char temp_str[8];
    snprintf(temp_str, sizeof(temp_str), "%d\xC2\xB0",
             (int)s_state.temperature);
    draw_text_centered(ctx, temp_str, day_font, p.text,
                       SX(120), SY(143), SX(46), emery ? 30 : 24);
  }

  // footer
  GFont footer_font = fonts_get_system_font(
      emery ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14);
  draw_text_centered(ctx, "Gran Turismo - '79", footer_font, p.footer,
                     s_w / 2, SY(160), s_w, emery ? 22 : 18);
}

static int condition_from_string(const char *c) {
  if (strcmp(c, "sun") == 0) return COND_SUN;
  if (strcmp(c, "partly_cloudy") == 0) return COND_PARTLY;
  if (strcmp(c, "cloudy") == 0) return COND_CLOUDY;
  if (strcmp(c, "light_rain") == 0 || strcmp(c, "heavy_rain") == 0)
    return COND_RAIN;
  if (strcmp(c, "light_snow") == 0 || strcmp(c, "heavy_snow") == 0)
    return COND_SNOW;
  if (strcmp(c, "rain_and_snow") == 0) return COND_RAIN_SNOW;
  if (strcmp(c, "storm") == 0) return COND_STORM;
  return COND_UNKNOWN;
}

static int32_t tuple_to_int32(const Tuple *t) {
  if (t->type == TUPLE_CSTRING) return atoi(t->value->cstring);
  if (t->type == TUPLE_UINT) {
    if (t->length == 1) return t->value->uint8;
    if (t->length == 2) return t->value->uint16;
    return (int32_t)t->value->uint32;
  }
  if (t->length == 1) return t->value->int8;
  if (t->length == 2) return t->value->int16;
  return t->value->int32;
}

static void flick_revert_callback(void *context) {
  (void)context;
  s_flick_timer = NULL;
  s_porthole_mode = PORTHOLE_MINUTES;
  if (s_canvas) layer_mark_dirty(s_canvas);
}

static void tap_handler(AccelAxisType axis, int32_t direction) {
  (void)axis;
  (void)direction;
  if (s_cfg.flick_mode == FLICK_OFF) return;

  if (s_cfg.flick_mode == FLICK_BATTERY_ONLY) {
    s_porthole_mode = (s_porthole_mode == PORTHOLE_MINUTES)
                          ? PORTHOLE_BATTERY : PORTHOLE_MINUTES;
  } else if (s_cfg.flick_mode == FLICK_STEPS_ONLY) {
    s_porthole_mode = (s_porthole_mode == PORTHOLE_MINUTES)
                          ? PORTHOLE_STEPS : PORTHOLE_MINUTES;
  } else {
    if (s_porthole_mode == PORTHOLE_MINUTES) {
      s_porthole_mode = PORTHOLE_BATTERY;
    } else if (s_porthole_mode == PORTHOLE_BATTERY) {
      s_porthole_mode = PORTHOLE_STEPS;
    } else {
      s_porthole_mode = PORTHOLE_MINUTES;
    }
  }

  if (s_flick_timer) {
    app_timer_cancel(s_flick_timer);
    s_flick_timer = NULL;
  }
  if (s_porthole_mode != PORTHOLE_MINUTES) {
    BatteryChargeState b = battery_state_service_peek();
    s_battery_pct = b.charge_percent;
    s_is_charging = b.is_charging;
    s_flick_timer = app_timer_register(FLICK_REVERT_MS,
                                       flick_revert_callback, NULL);
  }
  if (s_canvas) layer_mark_dirty(s_canvas);
}

static void sync_accel_subscription(void) {
  bool need_accel = (s_cfg.flick_mode != FLICK_OFF);
  if (need_accel && !s_accel_sub) {
    accel_tap_service_subscribe(tap_handler);
    s_accel_sub = true;
  } else if (!need_accel && s_accel_sub) {
    accel_tap_service_unsubscribe();
    s_accel_sub = false;
    if (s_flick_timer) {
      app_timer_cancel(s_flick_timer);
      s_flick_timer = NULL;
    }
    s_porthole_mode = PORTHOLE_MINUTES;
  }
}

static void inbox_received(DictionaryIterator *iterator, void *context) {
  bool changed = false;
  bool cfg_changed = false;
  bool got_sr = false, got_ss = false;
  int32_t new_sr = s_state.sunrise_min;
  int32_t new_ss = s_state.sunset_min;
  Tuple *t;
  if ((t = dict_find(iterator, MESSAGE_KEY_TEMPERATURE))) {
    s_state.temperature = tuple_to_int32(t);
    s_state.weather_valid = true;
    changed = true;
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_CONDITIONS)) &&
      t->type == TUPLE_CSTRING) {
    s_state.condition = condition_from_string(t->value->cstring);
    s_state.weather_valid = true;
    changed = true;
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_SUNRISE))) {
    int32_t sr = tuple_to_int32(t);
    if (sr >= 0 && sr <= 1439) {
      new_sr = sr;
      got_sr = true;
    }
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_SUNSET))) {
    int32_t ss = tuple_to_int32(t);
    if (ss >= 0 && ss <= 1439) {
      new_ss = ss;
      got_ss = true;
    }
  }
  if ((got_sr && got_ss) || (s_state.sun_valid && (got_sr || got_ss))) {
    s_state.sunrise_min = new_sr;
    s_state.sunset_min = new_ss;
    s_state.sun_valid = true;
    changed = true;
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_ThemeMode))) {
    int32_t mode = tuple_to_int32(t);
    if (mode >= 0 && mode <= 2) {
      s_state.theme_mode = mode;
      changed = true;
    }
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_ShowDate))) {
    s_cfg.show_date = (tuple_to_int32(t) != 0);
    cfg_changed = true;
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_ShowWeather))) {
    s_cfg.show_weather = (tuple_to_int32(t) != 0);
    cfg_changed = true;
  }
  if ((t = dict_find(iterator, MESSAGE_KEY_FlickMode))) {
    int32_t mode = tuple_to_int32(t);
    if (mode >= FLICK_OFF && mode <= FLICK_STEPS_ONLY) {
      s_cfg.flick_mode = mode;
      sync_accel_subscription();
      cfg_changed = true;
    }
  }
  if (changed) save_state();
  if (cfg_changed) save_cfg();
  if ((changed || cfg_changed) && s_canvas) layer_mark_dirty(s_canvas);
}

static void inbox_dropped(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "Inbox dropped: %d", (int)reason);
}

static void outbox_failed(DictionaryIterator *iterator, AppMessageResult reason,
                          void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "Outbox failed: %d", (int)reason);
}

static void request_weather(void) {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
    dict_write_uint8(iter, MESSAGE_KEY_REQUEST_WEATHER, 1);
    app_message_outbox_send();
  }
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  s_time = *tick_time;
  if (tick_time->tm_min % 30 == 0) request_weather();
  if (s_canvas) layer_mark_dirty(s_canvas);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_crank_path = gpath_create(&s_crank_info);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *window) {
  if (s_crank_path) {
    gpath_destroy(s_crank_path);
    s_crank_path = NULL;
  }
  if (s_canvas) {
    layer_destroy(s_canvas);
    s_canvas = NULL;
  }
}

static void init(void) {
  load_state();
  time_t now = time(NULL);
  struct tm *lt = localtime(&now);
  if (lt) s_time = *lt;
  app_message_register_inbox_received(inbox_received);
  app_message_register_inbox_dropped(inbox_dropped);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(256, 64);
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  sync_accel_subscription();
}

static void deinit(void) {
  if (s_flick_timer) {
    app_timer_cancel(s_flick_timer);
    s_flick_timer = NULL;
  }
  if (s_accel_sub) {
    accel_tap_service_unsubscribe();
    s_accel_sub = false;
  }
  tick_timer_service_unsubscribe();
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
