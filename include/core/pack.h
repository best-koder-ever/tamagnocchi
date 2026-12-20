// A content pack: a small text file on the card that a game reads when it
// starts - a level table, a story, the numbers of a wave. Text rather than a
// binary blob because a pack is something a person may want to edit on a
// computer, and because the reader can then be tested from both ends: good
// files, and every kind of broken one.
//
// This is only the reader. The grammar on top of it belongs to the game: a
// PackReader hands out lines (comments and blank lines skipped) and PackWords
// walks a line. Nothing is copied and nothing is allocated: a line is a view
// into the bytes, which may be a file on the card or a string in flash.
#pragma once

#include <cstdint>
#include <cstring>

namespace tama {

// One line (or one word) of a pack, as a view. `number` is the 1-based line in
// the file, so an error can say where.
struct PackLine {
  const char* text = nullptr;
  uint16_t length = 0;
  uint16_t number = 0;
};

inline bool packEquals(const PackLine& line, const char* word) {
  const size_t n = std::strlen(word);
  return line.length == n && std::memcmp(line.text, word, n) == 0;
}

// Parses a whole token as a signed integer: decimal, or 0x-prefixed hex. A
// token with anything left over ("12abc") is not a number.
inline bool packParseInt(const PackLine& w, int32_t& out) {
  if (w.length == 0) return false;
  const char* p = w.text;
  const char* end = w.text + w.length;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
  } else if (*p == '+') {
    ++p;
  }
  if (p >= end) return false;
  int64_t v = 0;
  if (end - p > 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
    p += 2;
    for (; p < end; ++p) {
      int d = -1;
      if (*p >= '0' && *p <= '9') d = *p - '0';
      else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
      else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
      if (d < 0) return false;
      v = v * 16 + d;
      if (v > 0x7FFFFFFF) return false;
    }
  } else {
    for (; p < end; ++p) {
      if (*p < '0' || *p > '9') return false;
      v = v * 10 + (*p - '0');
      if (v > 0x7FFFFFFF) return false;
    }
  }
  out = static_cast<int32_t>(neg ? -v : v);
  return true;
}

// Reads a pack one line at a time. Blank lines, lines starting with '#' and
// anything after a '#' that starts a line are skipped; "\r\n" and a last line
// with no newline are both fine, as is a UTF-8 BOM at the top. The caller keeps
// the bytes alive - this copies nothing.
class PackReader {
 public:
  PackReader(const char* bytes, uint32_t length) : p_(bytes), left_(length) {
    // A BOM is what an editor on Windows adds without asking; stepping over it
    // is cheaper than an afternoon of "why is the first key unknown".
    if (length >= 3 && static_cast<uint8_t>(bytes[0]) == 0xEF &&
        static_cast<uint8_t>(bytes[1]) == 0xBB && static_cast<uint8_t>(bytes[2]) == 0xBF) {
      p_ += 3;
      left_ -= 3;
    }
  }

  // The next line worth reading. false at the end of the pack.
  bool nextLine(PackLine& out) {
    while (left_ > 0) {
      const char* start = p_;
      uint32_t n = 0;
      while (left_ > 0 && *p_ != '\n') {
        ++p_;
        --left_;
        ++n;
      }
      if (left_ > 0) {   // step over the '\n'
        ++p_;
        --left_;
      }
      ++lineNo_;
      while (n > 0 && (start[n - 1] == '\r' || start[n - 1] == ' ' || start[n - 1] == '\t')) --n;
      uint32_t off = 0;
      while (off < n && (start[off] == ' ' || start[off] == '\t')) ++off;
      if (off >= n || start[off] == '#') continue;
      out.text = start + off;
      out.length = static_cast<uint16_t>((n - off) > 0xFFFFu ? 0xFFFFu : (n - off));
      out.number = static_cast<uint16_t>(lineNo_);
      return true;
    }
    return false;
  }

  // Number of lines read so far, skipped ones included.
  uint16_t lineNo() const { return static_cast<uint16_t>(lineNo_); }

 private:
  const char* p_;
  uint32_t left_;
  uint32_t lineNo_ = 0;
};

// Walks a line word by word. Tokens are separated by spaces or tabs.
class PackWords {
 public:
  explicit PackWords(const PackLine& line) : p_(line.text), end_(line.text + line.length) {}

  bool next(PackLine& out) {
    skip();
    if (p_ >= end_) return false;
    const char* start = p_;
    while (p_ < end_ && *p_ != ' ' && *p_ != '\t') ++p_;
    out.text = start;
    out.length = static_cast<uint16_t>(p_ - start);
    out.number = 0;
    return true;
  }

  // The next token as an integer. A token that is not a number is consumed and
  // false is returned, so a bad value is never silently read twice; `out` is
  // left alone.
  bool nextInt(int32_t& out) {
    PackLine w;
    if (!next(w)) return false;
    return packParseInt(w, out);
  }

  // Whatever is left after the last token, trimmed.
  PackLine rest() const {
    PackWords copy = *this;
    copy.skip();
    PackLine out;
    out.text = copy.p_;
    out.length = static_cast<uint16_t>(copy.end_ - copy.p_);
    out.number = 0;
    return out;
  }

 private:
  void skip() {
    while (p_ < end_ && (*p_ == ' ' || *p_ == '\t')) ++p_;
  }

  const char* p_;
  const char* end_;
};

}  // namespace tama
