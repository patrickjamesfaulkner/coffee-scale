// Text over a packet link (Bluetooth): received bytes become command lines, and replies
// are queued and sent a packet at a time. No Arduino dependencies, for desktop tests.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Received bytes -> lines. A line ends at a newline, or at a pause in the data, for
// apps that send each message without one. Not thread-safe: guard it if bytes arrive
// on another task.
class LineIn {
 public:
  static constexpr uint32_t PAUSE_MS = 300;   // a message with no newline ends after this

  void add(const char* data, size_t len, uint32_t nowMs);
  // Copies out the next whole line (without its newline) and returns true, if there is one
  bool take(char* out, size_t outLen, uint32_t nowMs);
  void clear() { len_ = 0; }

 private:
  char buf_[256];
  size_t len_ = 0;
  uint32_t lastMs_ = 0;
};

// Replies waiting to go out. Each line is sent with "\r\n", in pieces of up to the
// link's packet size. If too much is queued at once, the overflow is dropped.
class TextOut {
 public:
  void addLine(const char* text);
  size_t next(char* out, size_t maxLen);   // the next piece to send; 0 when there's nothing
  bool empty() const { return len_ == 0; }
  void clear() { len_ = 0; }

 private:
  char buf_[3072];
  size_t len_ = 0;
};
