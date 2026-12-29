#include <cstring>
#include <utility>
#include <vector>

#include "check.h"
#include "gfx.h"

using namespace sticky;

namespace {

struct Frame {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(Canvas::kBytes);
  Canvas canvas{bytes.data()};
  Frame() { canvas.clear(); }
};

// A tiny font: 'A' is a 2x3 block, 'B' one pixel one to the right of the pen, U+2026 and '.' only advance.
const uint8_t kBitmap[] = {0xC0, 0xC0, 0xC0, 0x80};
const Glyph kGlyphs[] = {
    {' ', 0, 0, 0, 0, 0, 2},  {'.', 0, 0, 0, 0, 0, 1},    {'A', 0, 2, 3, 0, -3, 3},
    {'B', 3, 1, 1, 1, -1, 4}, {0xE9, 0, 2, 3, 0, -3, 3}, {0x2026, 0, 0, 0, 0, 0, 5},
};
const Font kFont = {6, kGlyphs, kBitmap, 3};
const Font kNoEllipsis = {5, kGlyphs, kBitmap, 3};  // the same without U+2026

int count_level(const Canvas &c, uint8_t level) {
  int n = 0;
  for (int y = 0; y < Canvas::kHeight; y++)
    for (int x = 0; x < Canvas::kWidth; x++) n += c.get(x, y) == level;
  return n;
}

}  // namespace

TEST(set_get_and_clip) {
  Frame f;
  CHECK_EQ(f.bytes[0], 0xFF);
  f.canvas.set(0, 0, 0);
  f.canvas.set(3, 0, 1);
  f.canvas.set(799, 479, 2);
  f.canvas.set(-1, 0, 0);
  f.canvas.set(800, 0, 0);
  f.canvas.set(0, 480, 0);
  CHECK_EQ(f.bytes[0], 0x3D);  // 00 11 11 01
  CHECK_EQ(f.canvas.get(799, 479), 2);
  CHECK_EQ(f.bytes[Canvas::kBytes - 1], 0xFE);
  CHECK_EQ(f.canvas.get(-1, 5), 3);
  CHECK_EQ(count_level(f.canvas, 3), 800 * 480 - 3);
}

TEST(fill_rect_clips_and_covers_exactly) {
  Frame f;
  f.canvas.fill_rect(5, 7, 10, 3, 0);
  CHECK_EQ(count_level(f.canvas, 0), 30);
  CHECK_EQ(f.canvas.get(4, 7), 3);
  CHECK_EQ(f.canvas.get(5, 7), 0);
  CHECK_EQ(f.canvas.get(14, 9), 0);
  CHECK_EQ(f.canvas.get(15, 9), 3);
  CHECK_EQ(f.canvas.get(14, 10), 3);
  f.canvas.fill_rect(-10, -10, 15, 12, 1);
  f.canvas.fill_rect(795, 478, 100, 100, 1);
  CHECK_EQ(count_level(f.canvas, 1), 5 * 2 + 5 * 2);
  f.canvas.clear(2);
  CHECK_EQ(count_level(f.canvas, 2), 800 * 480);
}

TEST(round_rect_border_fill_and_corners) {
  Frame f;
  f.canvas.round_rect(10, 10, 20, 20, 5, 2, 0, 2);
  CHECK_EQ(f.canvas.get(10, 10), 3);  // cut corner
  CHECK_EQ(f.canvas.get(20, 10), 0);  // top border
  CHECK_EQ(f.canvas.get(20, 11), 0);
  CHECK_EQ(f.canvas.get(20, 12), 2);  // fill
  CHECK_EQ(f.canvas.get(10, 20), 0);  // left border
  CHECK_EQ(f.canvas.get(11, 20), 0);
  CHECK_EQ(f.canvas.get(12, 20), 2);
  CHECK_EQ(f.canvas.get(29, 29), 3);  // bottom right corner cut
  CHECK_EQ(f.canvas.get(29, 20), 0);
  CHECK_EQ(f.canvas.get(30, 20), 3);  // outside
  CHECK_EQ(f.canvas.get(20, 29), 0);
  CHECK_EQ(f.canvas.get(20, 30), 3);
  // Symmetric: as many pixels in each corner.
  CHECK_EQ(f.canvas.get(11, 11) == 3, f.canvas.get(28, 28) == 3);
  CHECK_EQ(f.canvas.get(11, 12), f.canvas.get(28, 27));
}

TEST(blit_with_mask_pixel_exact) {
  // 5x2: levels 0 1 2 3 0 / 1 1 1 1 1; mask: all but pixel (1,0), and only (4,1) in row 1.
  const uint8_t pixels[] = {0x1B, 0x00, 0x55, 0x40};
  const uint8_t mask[] = {0xB8, 0x08};
  const Image img = {5, 2, pixels, mask};
  Frame f;
  f.canvas.fill_rect(0, 0, 20, 20, 2);
  f.canvas.blit(img, 10, 10);
  CHECK_EQ(f.canvas.get(10, 10), 0);
  CHECK_EQ(f.canvas.get(11, 10), 2);  // masked out: background stays
  CHECK_EQ(f.canvas.get(12, 10), 2);
  CHECK_EQ(f.canvas.get(13, 10), 3);
  CHECK_EQ(f.canvas.get(14, 10), 0);
  CHECK_EQ(f.canvas.get(10, 11), 2);
  CHECK_EQ(f.canvas.get(13, 11), 2);
  CHECK_EQ(f.canvas.get(14, 11), 1);
  CHECK_EQ(f.canvas.get(15, 10), 2);  // nothing beyond the image
  const Image opaque = {5, 2, pixels, nullptr};
  f.canvas.blit(opaque, 10, 10);
  CHECK_EQ(f.canvas.get(11, 10), 1);
  CHECK_EQ(f.canvas.get(10, 11), 1);
}

TEST(blit_clips_at_frame_edges) {
  const uint8_t pixels[] = {0x00, 0x00, 0x00, 0x00};  // 5x2 black
  const Image img = {5, 2, pixels, nullptr};
  Frame f;
  f.canvas.blit(img, -3, -1);  // only (0..1, 0) visible
  CHECK_EQ(count_level(f.canvas, 0), 2);
  CHECK_EQ(f.canvas.get(0, 0), 0);
  CHECK_EQ(f.canvas.get(1, 0), 0);
  f.canvas.clear();
  f.canvas.blit(img, 797, 479);  // (797..799, 479)
  CHECK_EQ(count_level(f.canvas, 0), 3);
  CHECK_EQ(f.canvas.get(799, 479), 0);
  f.canvas.clear();
  f.canvas.blit(img, 800, 0);
  f.canvas.blit(img, -5, 0);
  f.canvas.blit(img, 0, 480);
  CHECK_EQ(count_level(f.canvas, 0), 0);
}

TEST(copy_frame) {
  std::vector<uint8_t> drawing(Canvas::kBytes, 0x1B);
  Frame f;
  f.canvas.copy_frame(drawing.data());
  CHECK(std::memcmp(f.bytes.data(), drawing.data(), Canvas::kBytes) == 0);
}

TEST(dither_counts_per_block) {
  const int expected[4] = {0, 5, 11, 16};
  std::vector<uint8_t> mono(Canvas::kMonoBytes);
  for (uint8_t level = 0; level < 4; level++) {
    Frame f;
    f.canvas.clear(level);
    f.canvas.to_mono(mono.data());
    for (int by : {0, 4, 476}) {
      for (int bx : {0, 8, 792}) {
        int white = 0;
        for (int y = by; y < by + 4; y++)
          for (int x = bx; x < bx + 4; x++) white += (mono[y * 100 + x / 8] >> (7 - x % 8)) & 1;
        CHECK_EQ(white, expected[level]);
      }
    }
  }
}

TEST(dither_uses_absolute_coordinates) {
  std::vector<uint8_t> mono(Canvas::kMonoBytes);
  Frame f;
  f.canvas.clear(1);
  f.canvas.to_mono(mono.data());
  auto white = [&](int x, int y) { return (mono[y * 100 + x / 8] >> (7 - x % 8)) & 1; };
  CHECK_EQ(white(0, 0), 1);  // Bayer 0
  CHECK_EQ(white(1, 0), 0);  // Bayer 8
  CHECK_EQ(white(2, 0), 1);  // Bayer 2
  CHECK_EQ(white(1, 1), 1);  // Bayer 4
  CHECK_EQ(white(0, 1), 0);  // Bayer 12
  CHECK_EQ(white(400, 200), white(0, 0));
  CHECK_EQ(white(401, 201), white(1, 1));
  f.canvas.set(0, 0, 0);  // black stays black, white stays white
  f.canvas.set(1, 0, 3);
  f.canvas.to_mono(mono.data());
  CHECK_EQ(white(0, 0), 0);
  CHECK_EQ(white(1, 0), 1);
}

TEST(text_draws_and_aligns) {
  Frame f;
  CHECK_EQ(Canvas::text_width(kFont, "AB"), 7);
  CHECK_EQ(Canvas::text_width(kFont, "A?A"), 6);  // unknown characters are skipped
  CHECK_EQ(Canvas::text_width(kFont, "\xC3\xA9"), 3);  // é
  CHECK_EQ(f.canvas.text(kFont, 100, 50, "AB"), 7);
  CHECK_EQ(count_level(f.canvas, 0), 7);
  CHECK_EQ(f.canvas.get(100, 47), 0);
  CHECK_EQ(f.canvas.get(101, 49), 0);
  CHECK_EQ(f.canvas.get(102, 49), 3);
  CHECK_EQ(f.canvas.get(100, 50), 3);  // nothing on or below the baseline
  CHECK_EQ(f.canvas.get(104, 49), 0);  // 'B' at pen 103 + left 1
  f.canvas.clear();
  f.canvas.text(kFont, 100, 50, "AB", Align::Center, 1);
  CHECK_EQ(f.canvas.get(97, 47), 1);  // 100 - 7 / 2
  CHECK_EQ(f.canvas.get(96, 47), 3);
  f.canvas.clear();
  f.canvas.text(kFont, 100, 50, "AB", Align::Right);
  CHECK_EQ(f.canvas.get(93, 47), 0);
  CHECK_EQ(f.canvas.get(97, 49), 0);  // 'B' at pen 96 + 1
  CHECK_EQ(count_level(f.canvas, 0), 7);
  f.canvas.clear();
  f.canvas.text(kFont, 0, 0, "\xFF" "A");  // a malformed byte is skipped, the A above the frame clipped
  CHECK_EQ(count_level(f.canvas, 0), 0);
}

TEST(fit_text_cuts_with_ellipsis) {
  char out[32];
  Canvas::fit_text(kFont, "AAA", 9, out, sizeof out);
  CHECK_STR(out, "AAA");  // fits exactly
  Canvas::fit_text(kFont, "AAAA", 10, out, sizeof out);
  CHECK_STR(out, "A\xE2\x80\xA6");  // A (3) + ellipsis (5) <= 10 < AA + ellipsis
  Canvas::fit_text(kNoEllipsis, "AAAA", 10, out, sizeof out);
  CHECK_STR(out, "AA...");
  Canvas::fit_text(kFont, "A AAAA", 11, out, sizeof out);
  CHECK_STR(out, "A\xE2\x80\xA6");  // the space before the cut is dropped
  Canvas::fit_text(kFont, "AAAAAA", 100, out, 5);  // fits in width but not in the buffer
  CHECK_STR(out, "A\xE2\x80\xA6");
  Canvas::fit_text(kFont, "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 10, out, sizeof out);
  CHECK_STR(out, "\xC3\xA9\xE2\x80\xA6");  // cut between characters, never inside one
}

TEST(wrap_text_greedy_lines) {
  char storage[64];
  const char *lines[3];
  int n = Canvas::wrap_text(kFont, "AA AA AA", 8, 3, storage, sizeof storage, lines);
  CHECK_EQ(n, 3);
  CHECK_STR(lines[0], "AA");
  CHECK_STR(lines[2], "AA");
  n = Canvas::wrap_text(kFont, "AA AA AA", 14, 3, storage, sizeof storage, lines);
  CHECK_EQ(n, 2);
  CHECK_STR(lines[0], "AA AA");
  CHECK_STR(lines[1], "AA");
  n = Canvas::wrap_text(kFont, "AA AA AA", 8, 2, storage, sizeof storage, lines);
  CHECK_EQ(n, 2);
  CHECK_STR(lines[0], "AA");
  CHECK_STR(lines[1], "A\xE2\x80\xA6");  // the rest did not fit the last line
  n = Canvas::wrap_text(kFont, "AAAA B", 10, 3, storage, sizeof storage, lines);
  CHECK_EQ(n, 2);
  CHECK_STR(lines[0], "A\xE2\x80\xA6");  // one word wider than a line
  CHECK_STR(lines[1], "B");
  n = Canvas::wrap_text(kFont, "  ", 10, 3, storage, sizeof storage, lines);
  CHECK_EQ(n, 0);
}

TEST(rotation_puts_the_viewers_top_left_in_the_right_panel_corner) {
  // Turned clockwise a quarter, the panel's left edge is on top: the viewer's top left is the panel's bottom left.
  const struct { uint8_t r; int w, h, px, py; } cases[] = {
      {0, 800, 480, 0, 0}, {1, 480, 800, 0, 479}, {2, 800, 480, 799, 479}, {3, 480, 800, 799, 0}};
  for (const auto &k : cases) {
    Frame f;
    f.canvas.set_rotation(k.r);
    CHECK_EQ(f.canvas.width(), k.w);
    CHECK_EQ(f.canvas.height(), k.h);
    f.canvas.set(0, 0, 0);
    f.canvas.set(1, 0, 1);  // one step right for the viewer
    Canvas panel(f.bytes.data());
    CHECK_EQ(panel.get(k.px, k.py), 0);
    int x = 1, y = 0;  // where the viewer's (1, 0) is on the panel: from_panel must map it back
    for (int px = 0; px < 800; px++)
      for (int py = 0; py < 480; py++)
        if (panel.get(px, py) == 1) x = px, y = py;
    from_panel(k.r, x, y);
    CHECK_EQ(x, 1);
    CHECK_EQ(y, 0);
    CHECK_EQ(f.canvas.get(1, 0), 1);
    CHECK_EQ(f.canvas.get(k.w, 0), 3);  // outside
  }
}

TEST(rotated_fill_rect_matches_set) {
  for (uint8_t r = 0; r < 4; r++) {
    Frame a, b;
    a.canvas.set_rotation(r);
    b.canvas.set_rotation(r);
    a.canvas.fill_rect(5, 7, 13, 21, 1);
    a.canvas.fill_rect(-3, 470, 40, 400, 2);  // clipped
    for (int y = 7; y < 28; y++)
      for (int x = 5; x < 18; x++) b.canvas.set(x, y, 1);
    for (int y = 470; y < 870; y++)
      for (int x = -3; x < 37; x++) b.canvas.set(x, y, 2);
    CHECK(a.bytes == b.bytes);
  }
}

TEST(from_panel_inverts_every_rotation) {
  for (uint8_t r = 0; r < 4; r++) {
    Frame f;
    f.canvas.set_rotation(r);
    const int w = f.canvas.width(), h = f.canvas.height();
    for (const auto &p : {std::pair{0, 0}, std::pair{w - 1, h - 1}, std::pair{123, 45}}) {
      f.canvas.clear();
      f.canvas.set(p.first, p.second, 0);
      Canvas panel(f.bytes.data());
      for (int py = 0; py < 480; py++)
        for (int px = 0; px < 800; px++)
          if (panel.get(px, py) == 0) {
            int x = px, y = py;
            from_panel(r, x, y);
            CHECK_EQ(x, p.first);
            CHECK_EQ(y, p.second);
          }
    }
  }
}

TEST(draw_frame_scales_and_keeps_flat_levels) {
  Frame src;
  src.canvas.fill_rect(0, 0, 400, 480, 0);  // left half black, right half white
  Frame f;
  f.canvas.set_rotation(1);
  f.canvas.draw_frame(src.bytes.data(), 0, 100, 480, 288);
  CHECK_EQ(f.canvas.get(10, 150), 0);
  CHECK_EQ(f.canvas.get(470, 150), 3);
  CHECK_EQ(f.canvas.get(10, 99), 3);  // outside the rect untouched
  // A flat grey stays that grey.
  src.canvas.fill_rect(0, 0, 800, 480, 2);
  f.canvas.draw_frame(src.bytes.data(), 0, 0, 480, 288);
  for (int y = 0; y < 288; y += 37)
    for (int x = 0; x < 480; x += 41) CHECK_EQ(f.canvas.get(x, y), 2);
}
