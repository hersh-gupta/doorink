#pragma once
// A plain 800x480 1-bit canvas. Knows nothing about the reader, so the same code draws on a PC for the tests.
#include <cstdint>
#include <initializer_list>
#include <string>

namespace dash {

struct Glyph { uint16_t code; int16_t w, h, x, y, adv; uint32_t bits; };
struct Font { const Glyph* glyphs; uint16_t count; int16_t cap; };  // cap: height of a capital or digit
struct IconBits { uint8_t size; uint32_t bits; };

extern const Font N268, N162, N146, N132, N92, N68, N54, B66, B48, B42, B34, T34, T28;
enum class Icon : uint8_t { Sun, Moon, Partly, Cloud, Fog, Drizzle, Rain, Snow, Storm };

class Canvas {
 public:
  static constexpr int W = 800, H = 480, BYTES = W / 8 * H;
  explicit Canvas(uint8_t* buffer) : fb_(buffer) {}
  void clear();
  void rect(int x, int y, int w, int h, bool black = true);
  void pill(int x, int y, int w, int h, bool black = true);  // fully rounded ends
  // Text with its left edge at x and its capitals centered on cy. Returns the x where it ends.
  int text(const Font& f, int x, int cy, const std::string& s, bool black = true, int spacing = 0);
  int textRight(const Font& f, int right, int cy, const std::string& s, bool black = true, int spacing = 0);
  int textCenter(const Font& f, int cx, int cy, const std::string& s, bool black = true, int spacing = 0);
  void icon(Icon i, int size, int x, int cy, bool black = true);  // size: 94, 80 or 56
  void picture();  // the whole screen: the one that stays while the reader is off
  void rotate180();
  static int width(const Font& f, const std::string& s, int spacing = 0);
  // The first font in which the text fits, or the last one.
  static const Font& fit(std::initializer_list<const Font*> fonts, const std::string& s, int maxWidth, int spacing = 0);
  static std::string ellipsize(const Font& f, const std::string& s, int maxWidth);

 private:
  void bits(uint32_t off, int w, int h, int x, int y, bool black);
  void set(int x, int y, bool black) {
    if (x < 0 || y < 0 || x >= W || y >= H) { clipped++; return; }
    uint8_t& b = fb_[y * (W / 8) + x / 8];
    const uint8_t m = 0x80 >> (x & 7);
    b = black ? b & ~m : b | m;  // the panel's polarity: 0 is black
  }
  uint8_t* fb_;

 public:
  int clipped = 0;  // pixels that fell off the canvas; the tests expect none
};

}  // namespace dash
