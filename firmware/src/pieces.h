// A long JSON text sent in pieces.
//
// The stick's whole state is the longest thing it tells a phone. Built as one document and copied
// into one text, it took about 22 KB of memory for a moment, with ten sticks. Here the text goes
// out through a small buffer instead, and whoever writes it builds one part at a time (the small
// fields, then one stick, then one song), each in a document of its own that is gone before the
// next. The reader gets the same text: one WebSocket message in fragments, or one chunked reply.
//
// No Arduino in this file: test/pieces runs it on a computer.
#pragma once
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace pieces {

// The text, through `size` bytes of `buf`. `send` gets each full buffer, and the rest at end().
// `first` is true for the first call and `last` for the one end() makes, which may be empty.
// When a send fails nothing more is sent and ok() is false: the writer may stop early.
class Out {
 public:
  typedef bool (*Send)(void* ctx, const char* data, size_t n, bool first, bool last);
  Out(char* buf, size_t size, Send send, void* ctx) : buf_(buf), size_(size), send_(send), ctx_(ctx) {}

  // what ArduinoJson's serializeJson asks of a writer
  size_t write(uint8_t c) { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t n) {
    for (size_t done = 0; ok_ && done < n;) {
      if (have_ == size_) flush(false);
      if (!ok_) break;
      size_t take = n - done < size_ - have_ ? n - done : size_ - have_;
      memcpy(buf_ + have_, p + done, take);
      have_ += take; done += take;
    }
    return ok_ ? n : 0;
  }
  void text(const char* s) { write((const uint8_t*)s, strlen(s)); }

  // The text is whole: sends what is left. False if any piece was not sent.
  bool end() {
    if (ok_ && !ended_) flush(true);
    ended_ = true;
    return ok_;
  }
  bool ok() const { return ok_; }
  size_t bytes() const { return bytes_; }        // sent so far
  int count() const { return count_; }           // pieces sent so far

 private:
  void flush(bool last) {
    ok_ = size_ && send_(ctx_, buf_, have_, count_ == 0, last);
    if (ok_) { bytes_ += have_; count_++; }
    have_ = 0;
  }
  char* buf_;
  size_t size_, have_ = 0, bytes_ = 0;
  Send send_;
  void* ctx_;
  int count_ = 0;
  bool ok_ = true, ended_ = false;
};

// One JSON object written part by part: open(), then members and keys in any order, then close().
class Object {
 public:
  explicit Object(Out& out) : out_(out) {}
  void open() { out_.text("{"); }
  void close() { out_.text("}"); }
  // Every member of `o`, as it would stand in `o` itself.
  void members(JsonObjectConst o) {
    for (JsonPairConst kv : o) { key(kv.key().c_str()); serializeJson(kv.value(), out_); }
  }
  // `"name":` and nothing after it: the caller writes the value.
  void key(const char* name) {
    if (any_) out_.text(",");
    any_ = true;
    JsonDocument k;                              // the document writes the quotes and escapes
    k.set(name);
    serializeJson(k, out_);
    out_.text(":");
  }
 private:
  Out& out_;
  bool any_ = false;
};

// One JSON array written an element at a time.
class Array {
 public:
  explicit Array(Out& out) : out_(out) {}
  void open() { out_.text("["); }
  void close() { out_.text("]"); }
  void add(JsonVariantConst v) {
    if (any_) out_.text(",");
    any_ = true;
    serializeJson(v, out_);
  }
 private:
  Out& out_;
  bool any_ = false;
};

}  // namespace pieces
