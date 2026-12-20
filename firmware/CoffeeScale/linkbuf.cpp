#include "linkbuf.h"
#include <string.h>

void LineIn::add(const char* data, size_t len, uint32_t nowMs) {
  for (size_t i = 0; i < len; i++) {
    if (data[i] == '\r') continue;
    if (len_ < sizeof buf_) buf_[len_++] = data[i];   // a line too long is cut short
  }
  lastMs_ = nowMs;
}

bool LineIn::take(char* out, size_t outLen, uint32_t nowMs) {
  if (!len_ || !outLen) return false;
  const char* nl = (const char*)memchr(buf_, '\n', len_);
  size_t lineLen, used;
  if (nl) {
    lineLen = (size_t)(nl - buf_);
    used = lineLen + 1;
  } else if (nowMs - lastMs_ >= PAUSE_MS || len_ == sizeof buf_) {
    lineLen = used = len_;
  } else {
    return false;
  }
  const size_t n = lineLen < outLen - 1 ? lineLen : outLen - 1;
  memcpy(out, buf_, n);
  out[n] = 0;
  memmove(buf_, buf_ + used, len_ - used);
  len_ -= used;
  return true;
}

void TextOut::addLine(const char* text) {
  const size_t n = strlen(text);
  if (len_ + n + 2 > sizeof buf_) return;
  memcpy(buf_ + len_, text, n);
  memcpy(buf_ + len_ + n, "\r\n", 2);
  len_ += n + 2;
}

size_t TextOut::next(char* out, size_t maxLen) {
  const size_t n = len_ < maxLen ? len_ : maxLen;
  memcpy(out, buf_, n);
  memmove(buf_, buf_ + n, len_ - n);
  len_ -= n;
  return n;
}
