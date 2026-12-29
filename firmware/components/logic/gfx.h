// The 800x480 frame at 2 bits per pixel, and drawing on it. Pure C++: host-tested in firmware/test.
//
// Rotation: the Sticky turned `rotation` quarter turns clockwise (seen from the front) from upright landscape, the
// grey AI button on top (0). Drawing uses the viewer's upright coordinates: 800x480 for 0 and 2, 480x800 for 1 and 3;
// the canvas puts each pixel where the panel shows it upright. The buffer itself is always the panel's 800x480.
//
// Pixel format everywhere (frame, images, drawings from the service): rows top to bottom, 4 pixels per byte with the
// leftmost in the most significant bits, 0 = black ... 3 = white. A row of an image is padded to whole bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace sticky {

// An image converted at build time from assets/ (firmware/gen/images.py).
struct Image {
  uint16_t w, h;
  const uint8_t *pixels;  // 2 bpp, rows of (w + 3) / 4 bytes
  const uint8_t *mask;    // 1 bpp, rows of (w + 7) / 8 bytes, MSB = leftmost, 1 = opaque; nullptr = all opaque
};

// A glyph of a font rasterised at build time (firmware/gen/fonts.py): 1 bpp, 1 = ink, rows of (w + 7) / 8 bytes.
struct Glyph {
  uint32_t codepoint;
  uint32_t offset;  // of its bitmap in Font::bitmap
  uint8_t w, h;
  int16_t left;  // x of the bitmap's left edge relative to the pen position
  int16_t top;   // y of the bitmap's top edge relative to the baseline (negative = above)
  uint16_t advance;
};

struct Font {
  uint16_t glyph_count;
  const Glyph *glyphs;  // sorted by codepoint
  const uint8_t *bitmap;
  uint8_t ascent;  // height of the digits above the baseline, for vertical centring
};

enum class Align : uint8_t { Left, Center, Right };

class Canvas {
 public:
  static constexpr int kWidth = 800;
  static constexpr int kHeight = 480;
  static constexpr int kStride = kWidth / 4;
  static constexpr size_t kBytes = size_t(kStride) * kHeight;  // 96,000
  static constexpr size_t kMonoBytes = size_t(kWidth / 8) * kHeight;  // 48,000

  explicit Canvas(uint8_t *buffer) : buf_(buffer) {}
  uint8_t *data() { return buf_; }
  const uint8_t *data() const { return buf_; }

  void set_rotation(uint8_t rotation) { rotation_ = rotation & 3; }
  uint8_t rotation() const { return rotation_; }
  bool portrait() const { return rotation_ & 1; }
  int width() const { return portrait() ? kHeight : kWidth; }   // in the viewer's coordinates
  int height() const { return portrait() ? kWidth : kHeight; }

  void clear(uint8_t level = 3);
  // Everything below takes the viewer's coordinates and clips to the frame.
  void set(int x, int y, uint8_t level);
  uint8_t get(int x, int y) const;  // 3 outside the frame
  void fill_rect(int x, int y, int w, int h, uint8_t level);
  // A rounded rectangle: `border` px of border_level inside the rect, the rest filled with fill_level.
  void round_rect(int x, int y, int w, int h, int radius, int border, uint8_t border_level, uint8_t fill_level);
  // Draws the opaque pixels of an image with its top-left corner at (x, y), clipped to the frame.
  void blit(const Image &img, int x, int y);
  // A raw 800x480 2-bpp frame (a drawing), copied as is: upright in landscape (rotation 0), whatever the rotation.
  void copy_frame(const uint8_t *frame);
  // A raw 800x480 frame scaled into the rect x, y, w, h (keep 5:3): each target pixel the mean of its source area,
  // Floyd-Steinberg dithered back to the 4 levels.
  void draw_frame(const uint8_t *frame, int x, int y, int w, int h);

  // UTF-8 text in black (or `level`) with its baseline at y. Returns the width. Unknown characters are skipped.
  int text(const Font &font, int x, int baseline, const char *utf8, Align align = Align::Left, uint8_t level = 0);
  static int text_width(const Font &font, const char *utf8);
  // Copies as much of utf8 as fits in max_width into out (size out_size), ending in "…" if it was cut.
  static void fit_text(const Font &font, const char *utf8, int max_width, char *out, size_t out_size);
  // Splits utf8 at spaces into at most max_lines lines that fit max_width; the last line is cut with "…" if needed.
  // Returns the number of lines; line i starts at lines[i] (pointers into `storage`, which must hold strlen + lines).
  static int wrap_text(const Font &font, const char *utf8, int max_width, int max_lines, char *storage,
                       size_t storage_size, const char **lines);

  // The frame in 1 bpp (1 = white) for a black-and-white partial refresh: a 4x4 ordered (Bayer) dither in absolute
  // screen coordinates, as docs/weer-layout.md defines it. out holds kMonoBytes. Panel coordinates, any rotation.
  void to_mono(uint8_t *out) const;

 private:
  void to_panel(int &x, int &y) const;  // viewer -> panel
  void set_panel(int x, int y, uint8_t level);
  uint8_t *buf_;
  uint8_t rotation_ = 0;
};

// A point on the panel's 800x480 (as the touch driver reports it) in the viewer's coordinates for this rotation.
void from_panel(uint8_t rotation, int &x, int &y);

}  // namespace sticky
