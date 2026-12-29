#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace sticky {

namespace {

constexpr uint32_t kEllipsis = 0x2026;

// Decodes one UTF-8 character and advances p; malformed bytes come out as U+FFFD, one byte at a time.
uint32_t next_codepoint(const char *&p) {
  const auto *s = reinterpret_cast<const unsigned char *>(p);
  const unsigned char c = s[0];
  int n;
  uint32_t cp;
  if (c < 0x80) { n = 1; cp = c; }
  else if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
  else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
  else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
  else { p += 1; return 0xFFFD; }
  for (int i = 1; i < n; i++) {
    if ((s[i] & 0xC0) != 0x80) { p += 1; return 0xFFFD; }
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  p += n;
  return cp;
}

const Glyph *find_glyph(const Font &font, uint32_t cp) {
  const Glyph *end = font.glyphs + font.glyph_count;
  const Glyph *g = std::lower_bound(font.glyphs, end, cp, [](const Glyph &a, uint32_t v) { return a.codepoint < v; });
  return g != end && g->codepoint == cp ? g : nullptr;
}

int advance(const Font &font, uint32_t cp) {
  const Glyph *g = find_glyph(font, cp);
  return g != nullptr ? g->advance : 0;
}

// Width of the first n bytes of s.
int width_n(const Font &font, const char *s, size_t n) {
  int w = 0;
  const char *end = s + n;
  while (s < end && *s != '\0') w += advance(font, next_codepoint(s));
  return w;
}

// The horizontal span [x0, x1) of row py inside a rounded rectangle, by pixel centres. False outside it.
bool round_span(int x, int y, int w, int h, int r, int py, int &x0, int &x1) {
  if (w <= 0 || h <= 0 || py < y || py >= y + h) return false;
  r = std::min(r, std::min(w, h) / 2);
  const double cy = py + 0.5;
  double dy = 0;
  if (cy < y + r) dy = y + r - cy;
  else if (cy > y + h - r) dy = cy - (y + h - r);
  double inset = 0;
  if (dy > 0) {
    if (dy >= r) return false;
    inset = r - std::sqrt(double(r) * r - dy * dy);
  }
  x0 = static_cast<int>(std::ceil(x + inset - 0.5));
  x1 = static_cast<int>(std::floor(x + w - inset - 0.5)) + 1;
  return x1 > x0;
}

}  // namespace

void Canvas::clear(uint8_t level) { std::memset(buf_, (level & 3) * 0x55, kBytes); }

// Turned r quarter turns clockwise, the panel's bottom-left corner (r 1) or top-right corner (r 3) is the viewer's
// top left.
void Canvas::to_panel(int &x, int &y) const {
  const int vx = x, vy = y;
  switch (rotation_) {
    case 1: x = vy; y = kHeight - 1 - vx; break;
    case 2: x = kWidth - 1 - vx; y = kHeight - 1 - vy; break;
    case 3: x = kWidth - 1 - vy; y = vx; break;
    default: break;
  }
}

void from_panel(uint8_t rotation, int &x, int &y) {
  const int px = x, py = y;
  switch (rotation & 3) {
    case 1: x = Canvas::kHeight - 1 - py; y = px; break;
    case 2: x = Canvas::kWidth - 1 - px; y = Canvas::kHeight - 1 - py; break;
    case 3: x = py; y = Canvas::kWidth - 1 - px; break;
    default: break;
  }
}

void Canvas::set_panel(int x, int y, uint8_t level) {
  uint8_t &b = buf_[y * kStride + x / 4];
  const int shift = 6 - 2 * (x & 3);
  b = static_cast<uint8_t>((b & ~(3 << shift)) | ((level & 3) << shift));
}

void Canvas::set(int x, int y, uint8_t level) {
  if (x < 0 || y < 0 || x >= width() || y >= height()) return;
  to_panel(x, y);
  set_panel(x, y, level);
}

uint8_t Canvas::get(int x, int y) const {
  if (x < 0 || y < 0 || x >= width() || y >= height()) return 3;
  to_panel(x, y);
  return (buf_[y * kStride + x / 4] >> (6 - 2 * (x & 3))) & 3;
}

void Canvas::fill_rect(int x, int y, int w, int h, uint8_t level) {
  int x0 = std::max(x, 0), x1 = std::min(x + w, width());
  int y0 = std::max(y, 0), y1 = std::min(y + h, height());
  if (x0 >= x1 || y0 >= y1) return;
  // A rectangle stays one on the panel: its two corners, ordered again.
  int ax = x0, ay = y0, bx = x1 - 1, by = y1 - 1;
  to_panel(ax, ay);
  to_panel(bx, by);
  x0 = std::min(ax, bx), x1 = std::max(ax, bx) + 1;
  y0 = std::min(ay, by), y1 = std::max(ay, by) + 1;
  const uint8_t full = (level & 3) * 0x55;
  for (int py = y0; py < y1; py++) {
    int px = x0;
    for (; px < x1 && (px & 3) != 0; px++) set_panel(px, py, level);
    const int bytes = (x1 - px) / 4;
    std::memset(buf_ + py * kStride + px / 4, full, bytes);
    for (px += bytes * 4; px < x1; px++) set_panel(px, py, level);
  }
}

void Canvas::round_rect(int x, int y, int w, int h, int radius, int border, uint8_t border_level,
                        uint8_t fill_level) {
  const int ix = x + border, iy = y + border, iw = w - 2 * border, ih = h - 2 * border;
  const int ir = std::max(radius - border, 0);
  for (int py = std::max(y, 0); py < std::min(y + h, height()); py++) {
    int ox0, ox1;
    if (!round_span(x, y, w, h, radius, py, ox0, ox1)) continue;
    int fx0, fx1;
    if (!round_span(ix, iy, iw, ih, ir, py, fx0, fx1)) {
      fill_rect(ox0, py, ox1 - ox0, 1, border_level);
      continue;
    }
    fill_rect(ox0, py, fx0 - ox0, 1, border_level);
    fill_rect(fx0, py, fx1 - fx0, 1, fill_level);
    fill_rect(fx1, py, ox1 - fx1, 1, border_level);
  }
}

void Canvas::blit(const Image &img, int x, int y) {
  const int stride = (img.w + 3) / 4, mask_stride = (img.w + 7) / 8;
  const int sx0 = std::max(0, -x), sx1 = std::min<int>(img.w, width() - x);
  const int sy0 = std::max(0, -y), sy1 = std::min<int>(img.h, height() - y);
  for (int sy = sy0; sy < sy1; sy++) {
    const uint8_t *row = img.pixels + sy * stride;
    const uint8_t *mask = img.mask != nullptr ? img.mask + sy * mask_stride : nullptr;
    for (int sx = sx0; sx < sx1; sx++) {
      if (mask != nullptr && !(mask[sx / 8] & (0x80 >> (sx & 7)))) continue;
      set(x + sx, y + sy, (row[sx / 4] >> (6 - 2 * (sx & 3))) & 3);
    }
  }
}

void Canvas::copy_frame(const uint8_t *frame) { std::memcpy(buf_, frame, kBytes); }

void Canvas::draw_frame(const uint8_t *frame, int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  // Error diffusion over the target rows: this row's and the next row's carried error, in 1/16 of a level unit.
  std::vector<int> err(size_t(w) + 2), next(size_t(w) + 2);
  for (int ty = 0; ty < h; ty++) {
    std::fill(next.begin(), next.end(), 0);
    const int sy0 = ty * kHeight / h, sy1 = std::max(sy0 + 1, (ty + 1) * kHeight / h);
    for (int tx = 0; tx < w; tx++) {
      const int sx0 = tx * kWidth / w, sx1 = std::max(sx0 + 1, (tx + 1) * kWidth / w);
      int sum = 0;
      for (int sy = sy0; sy < sy1; sy++)
        for (int sx = sx0; sx < sx1; sx++) sum += (frame[sy * kStride + sx / 4] >> (6 - 2 * (sx & 3))) & 3;
      // The mean in 1/16 level units (0 .. 48) plus the error carried here.
      const int want = sum * 16 / ((sy1 - sy0) * (sx1 - sx0)) + err[size_t(tx) + 1] / 16;
      const int level = std::clamp((want + 8) / 16, 0, 3);
      const int e = want - level * 16;  // in 1/16 units; spread as 7/16, 3/16, 5/16, 1/16 (kept x16 for precision)
      err[size_t(tx) + 2] += e * 7;
      next[size_t(tx)] += e * 3;
      next[size_t(tx) + 1] += e * 5;
      next[size_t(tx) + 2] += e * 1;
      set(x + tx, y + ty, uint8_t(level));
    }
    std::swap(err, next);
  }
}

int Canvas::text_width(const Font &font, const char *utf8) { return width_n(font, utf8, std::strlen(utf8)); }

int Canvas::text(const Font &font, int x, int baseline, const char *utf8, Align align, uint8_t level) {
  const int width = text_width(font, utf8);
  if (align == Align::Center) x -= width / 2;
  else if (align == Align::Right) x -= width;
  for (const char *p = utf8; *p != '\0';) {
    const Glyph *g = find_glyph(font, next_codepoint(p));
    if (g == nullptr) continue;
    const uint8_t *bits = font.bitmap + g->offset;
    const int row_bytes = (g->w + 7) / 8;
    for (int gy = 0; gy < g->h; gy++)
      for (int gx = 0; gx < g->w; gx++)
        if (bits[gy * row_bytes + gx / 8] & (0x80 >> (gx & 7))) set(x + g->left + gx, baseline + g->top + gy, level);
    x += g->advance;
  }
  return width;
}

void Canvas::fit_text(const Font &font, const char *utf8, int max_width, char *out, size_t out_size) {
  if (out_size == 0) return;
  const size_t len = std::strlen(utf8);
  if (len < out_size && text_width(font, utf8) <= max_width) {
    std::memcpy(out, utf8, len + 1);
    return;
  }
  const bool has_ellipsis = find_glyph(font, kEllipsis) != nullptr;
  const char *ellipsis = has_ellipsis ? "\xE2\x80\xA6" : "...";
  const size_t ellipsis_len = std::strlen(ellipsis);
  const int ellipsis_width = has_ellipsis ? advance(font, kEllipsis) : 3 * advance(font, '.');
  size_t kept = 0;
  int width = 0;
  for (const char *p = utf8; *p != '\0';) {
    const char *start = p;
    const int w = advance(font, next_codepoint(p));
    const size_t bytes = static_cast<size_t>(p - start);
    if (width + w + ellipsis_width > max_width || kept + bytes + ellipsis_len + 1 > out_size) break;
    width += w;
    kept += bytes;
  }
  while (kept > 0 && utf8[kept - 1] == ' ') kept--;
  if (kept + ellipsis_len + 1 > out_size) {  // not even room for the ellipsis
    out[0] = '\0';
    return;
  }
  std::memcpy(out, utf8, kept);
  std::memcpy(out + kept, ellipsis, ellipsis_len + 1);
}

int Canvas::wrap_text(const Font &font, const char *utf8, int max_width, int max_lines, char *storage,
                      size_t storage_size, const char **lines) {
  const int space = advance(font, ' ');
  const char *p = utf8;
  size_t used = 0;
  int count = 0;
  while (count < max_lines && used < storage_size) {
    while (*p == ' ') p++;
    if (*p == '\0') break;
    // Greedy: whole words while they fit; a first word wider than the line ends it on its own.
    const char *end = p;
    int width = 0;
    for (const char *q = p;;) {
      const char *word = q;
      while (*word == ' ') word++;
      const char *word_end = word;
      while (*word_end != '\0' && *word_end != ' ') word_end++;
      if (word == word_end) break;
      const int w = (end == p ? 0 : int(word - q) * space) + width_n(font, word, size_t(word_end - word));
      if (end != p && width + w > max_width) break;
      width += w;
      end = q = word_end;
      if (width > max_width) break;
    }
    const char *rest = end;
    while (*rest == ' ') rest++;
    const bool last = count == max_lines - 1;
    char *line = storage + used;
    const size_t room = storage_size - used;
    if ((last && *rest != '\0') || width > max_width) {
      // The rest of the text on the last line, or a word too wide for any line: cut it with an ellipsis.
      char source[256];
      size_t n = last ? std::strlen(p) : size_t(end - p);
      if (n >= sizeof source) {
        n = sizeof source - 1;
        while (n > 0 && (static_cast<unsigned char>(p[n]) & 0xC0) == 0x80) n--;
      }
      std::memcpy(source, p, n);
      source[n] = '\0';
      fit_text(font, source, max_width, line, room);
    } else {
      const size_t n = size_t(end - p);
      if (n + 1 > room) break;
      std::memcpy(line, p, n);
      line[n] = '\0';
    }
    lines[count++] = line;
    used += std::strlen(line) + 1;
    p = last ? p + std::strlen(p) : end;
  }
  return count;
}

void Canvas::to_mono(uint8_t *out) const {
  static const uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  // white[level][row][column]
  bool white[4][4][4];
  for (int level = 0; level < 4; level++)
    for (int by = 0; by < 4; by++)
      for (int bx = 0; bx < 4; bx++) white[level][by][bx] = level * 85 * 16 > kBayer[by][bx] * 255 + 127;
  for (int y = 0; y < kHeight; y++) {
    const uint8_t *row = buf_ + y * kStride;
    for (int xb = 0; xb < kWidth / 8; xb++) {
      uint8_t bits = 0;
      for (int i = 0; i < 8; i++) {
        const int x = xb * 8 + i;
        const int level = (row[x / 4] >> (6 - 2 * (x & 3))) & 3;
        if (white[level][y & 3][x & 3]) bits |= 0x80 >> i;
      }
      out[y * (kWidth / 8) + xb] = bits;
    }
  }
}

}  // namespace sticky
