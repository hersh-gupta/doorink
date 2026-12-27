#include "gfx.h"

#include <cstring>
#include <utility>

namespace dash {
extern const uint8_t kBits[];
extern const IconBits kIcons[];
extern const uint32_t kPictureBytes;
extern const uint8_t kPicture[];

namespace {
uint32_t nextCode(const std::string& s, size_t& i) {
  const auto at = [&](size_t k) { return k < s.size() ? static_cast<uint8_t>(s[k]) : 0; };
  const uint8_t c = at(i++);
  if (c < 0x80) return c;
  int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
  uint32_t code = c & (0x3F >> more);
  while (more-- && (at(i) & 0xC0) == 0x80) code = code << 6 | (at(i++) & 0x3F);
  return code;
}

const Glyph* find(const Font& f, uint32_t code) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (f.glyphs[mid].code == code) return &f.glyphs[mid];
    if (f.glyphs[mid].code < code) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;  // a character the font does not have is left out
}
}  // namespace

void Canvas::clear() { memset(fb_, 0xFF, BYTES); }

void Canvas::rect(int x, int y, int w, int h, bool black) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) set(i, j, black);
}

void Canvas::pill(int x, int y, int w, int h, bool black) {
  const int r = h / 2;
  for (int j = 0; j < h; j++) {
    for (int i = 0; i < w; i++) {
      const int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0, dy = 2 * j - (h - 1);
      if (4 * dx * dx + dy * dy <= h * h) set(x + i, y + j, black);
    }
  }
}

void Canvas::bits(uint32_t off, int w, int h, int x, int y, bool black) {
  const uint8_t* p = kBits + off;
  const int stride = (w + 7) / 8;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++)
      if (p[j * stride + i / 8] & (0x80 >> (i & 7))) set(x + i, y + j, black);
}

int Canvas::width(const Font& f, const std::string& s, int spacing) {
  int w = 0;
  for (size_t i = 0; i < s.size();)
    if (const Glyph* g = find(f, nextCode(s, i))) w += g->adv + spacing;
  return w ? w - spacing : 0;
}

int Canvas::text(const Font& f, int x, int cy, const std::string& s, bool black, int spacing) {
  const int base = cy + f.cap / 2;
  for (size_t i = 0; i < s.size();) {
    const Glyph* g = find(f, nextCode(s, i));
    if (!g) continue;
    bits(g->bits, g->w, g->h, x + g->x, base + g->y, black);
    x += g->adv + spacing;
  }
  return x - spacing;
}

int Canvas::textRight(const Font& f, int right, int cy, const std::string& s, bool black, int spacing) {
  return text(f, right - width(f, s, spacing), cy, s, black, spacing);
}

int Canvas::textCenter(const Font& f, int cx, int cy, const std::string& s, bool black, int spacing) {
  return text(f, cx - width(f, s, spacing) / 2, cy, s, black, spacing);
}

void Canvas::icon(Icon i, int size, int x, int cy, bool black) {
  for (int k = 0; k < 3; k++) {
    const IconBits& b = kIcons[static_cast<int>(i) * 3 + k];
    if (b.size == size) bits(b.bits, size, size, x, cy - size / 2, black);
  }
}

void Canvas::picture() {
  int at = 0;
  for (uint32_t i = 0; i + 1 < kPictureBytes; i += 2)  // a count and a value
    for (int n = kPicture[i]; n && at < BYTES; n--) fb_[at++] = kPicture[i + 1];
}

void Canvas::rotate180() {
  const auto flip = [](uint8_t b) {
    b = b >> 4 | b << 4;
    b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
    return static_cast<uint8_t>((b & 0xAA) >> 1 | (b & 0x55) << 1);
  };
  for (int i = 0, j = BYTES - 1; i < j; i++, j--) {
    const uint8_t a = flip(fb_[i]);
    fb_[i] = flip(fb_[j]);
    fb_[j] = a;
  }
}

const Font& Canvas::fit(std::initializer_list<const Font*> fonts, const std::string& s, int maxWidth, int spacing) {
  const Font* last = nullptr;
  for (const Font* f : fonts) {
    last = f;
    if (width(*f, s, spacing) <= maxWidth) break;
  }
  return *last;
}

std::string Canvas::ellipsize(const Font& f, const std::string& s, int maxWidth) {
  if (width(f, s) <= maxWidth) return s;
  std::string t = s;
  while (!t.empty() && width(f, t + "…") > maxWidth) {
    while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back();
    if (!t.empty()) t.pop_back();
    while (!t.empty() && t.back() == ' ') t.pop_back();
  }
  return t + "…";
}

}  // namespace dash
