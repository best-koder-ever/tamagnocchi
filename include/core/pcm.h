// -----------------------------------------------------------------------------
// tamagnocchi — the stream ring: the card on one side, the audio interrupt on
// the other
//
// A streamed track cannot be read where it is played: the audio interrupt has
// 7.9 ms per 256 samples and a card read is a card read. So the main loop reads
// the file into this ring and the interrupt takes a block per refill. One
// producer, one consumer, each owning its own index, so there is no lock and
// no interrupt can see a half-written block: the consumer only ever reads what
// the producer has already published by moving its index.
//
// Both indices count samples from the day the stream began and are allowed to
// wrap, so the buffer needs no special case when it does.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

namespace tama {

class PcmRing {
 public:
  // 4096 samples is 126 ms at 32.47 kHz: five times the longest stall the
  // frame governor has ever measured (65 ms while USB was busy), and 8 KB of
  // the 88 KB that is free on the board.
  static constexpr uint32_t kCapacity = 4096;

  uint32_t buffered() const { return head_ - tail_; }
  uint32_t space() const { return kCapacity - buffered(); }

  // Producer (the main loop). Returns how many samples it took.
  uint32_t push(const int16_t* src, uint32_t n) {
    uint32_t room = space();
    uint32_t k = n < room ? n : room;
    for (uint32_t i = 0; i < k; ++i) {
      buf_[(head_ + i) & (kCapacity - 1)] = src[i];
    }
    head_ += k;
    return k;
  }

  // Consumer (the audio interrupt). Returns how many samples it gave; the rest
  // of `dst` is left untouched, so the caller decides what "no data" sounds
  // like rather than inheriting old samples.
  uint32_t pop(int16_t* dst, uint32_t n) {
    uint32_t have = buffered();
    uint32_t k = n < have ? n : have;
    for (uint32_t i = 0; i < k; ++i) {
      dst[i] = buf_[(tail_ + i) & (kCapacity - 1)];
    }
    tail_ += k;
    return k;
  }

  // Drops everything buffered. Only while nobody is popping (the stream is
  // stopped or paused, so the interrupt has nothing to read).
  void reset() {
    tail_ = head_;
  }

  uint32_t pushed() const { return head_; }
  uint32_t popped() const { return tail_; }

 private:
  int16_t buf_[kCapacity];
  volatile uint32_t head_ = 0;   // written by the producer only
  volatile uint32_t tail_ = 0;   // written by the consumer only
};

}  // namespace tama
