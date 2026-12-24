#include "hal/audio.h"

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"

namespace tama {
namespace hal {
namespace {

// One PWM period per sample. 133 MHz / 4096 = 32.47 kHz, which is both the
// sample rate and the carrier: 12-bit samples at 32 kHz sound far better than a
// 1 kHz square, and the carrier is high enough that the amplifier's input
// coupling attenuates it away.
//
// It used to be a divider of 4 with a wrap of 1024: the same 32.47 kHz, the same
// carrier, but only 10 bits of duty. The divider was buying nothing - a counter
// with a wrap of 4095 already runs a full period in 1/32 kHz - and the four
// missing bits were 12 dB of quantisation noise, which is what the hiss was.
constexpr uint32_t kWrapSteps = static_cast<uint32_t>(kPwmSteps);   // 4096: 12 bits of duty
constexpr uint32_t kPwmDivider = 1;
constexpr uint16_t kBlock = 256;                  // 7.9 ms per buffer
constexpr uint16_t kCenter = static_cast<uint16_t>(kPwmCenter);  // silence is a constant 50 %

// A piezo is not an amplifier: it gets the same duty the PAM8403's input does
// (which is already scaled down for 24 dB of gain, 35 % master at boot) and
// turns it into sound with no gain stage behind it, so it needs several times
// the swing. That is kBuzzerTrimPercent in core/mixer.h, next to the speaker's
// trim, so the balance between the two outputs can be asserted from the host.

// The interrupt handlers are C functions, so they need a way back to the object.
AudioEngine* g_engine = nullptr;
int g_chA = -1;
int g_chB = -1;
uint32_t* g_bufA = nullptr;
uint32_t* g_bufB = nullptr;

volatile uint32_t g_isrCount = 0;
volatile uint32_t g_spurious = 0;

void dmaIsr() {
  ++g_isrCount;
  const uint32_t pending = dma_hw->ints0 & (0xFFFFFFFFu << 0);
  bool did = false;
  if (g_chA >= 0 && (pending & (1u << g_chA))) {
    dma_hw->ints0 = 1u << g_chA;
    if (g_engine) g_engine->refill(g_bufA, kBlock);
    // A chain trigger does not necessarily reload TRANS_COUNT, so put the count
    // and the read address back explicitly. Without this the channel restarts
    // with whatever was left and the whole loop runs at a fraction of the PWM
    // rate - which is exactly what the board reported: 6.5 kHz of a 32.5 kHz
    // wrap, with the CPU busy in the interrupt.
    dma_channel_set_trans_count(g_chA, kBlock, false);
    dma_channel_set_read_addr(g_chA, g_bufA, false);
    did = true;
  }
  if (g_chB >= 0 && (pending & (1u << g_chB))) {
    dma_hw->ints0 = 1u << g_chB;
    if (g_engine) g_engine->refill(g_bufB, kBlock);
    dma_channel_set_trans_count(g_chB, kBlock, false);
    dma_channel_set_read_addr(g_chB, g_bufB, false);
    did = true;
  }
  if (!did) ++g_spurious;
}

}  // namespace

void AudioEngine::begin(uint8_t pin) {
  pin_ = pin;
  slice_ = pwm_gpio_to_slice_num(pin_);
  channelB_ = pwm_gpio_to_channel(pin_) == PWM_CHAN_B;

  const uint32_t sysHz = clock_get_hz(clk_sys);
  const uint32_t rate = sysHz / (kPwmDivider * kWrapSteps);
  mixer_.begin(rate);
  mixer_.setVolume(kDefaultVolumePercent);

  for (uint16_t i = 0; i < kBlock; ++i) samples_[i] = 0;

  static uint32_t bufA[kBlock];
  static uint32_t bufB[kBlock];
  const uint32_t idle = channelB_ ? (uint32_t)kCenter << 16 : kCenter;
  for (uint16_t i = 0; i < kBlock; ++i) {
    bufA[i] = idle;
    bufB[i] = idle;
  }
  g_bufA = bufA;
  g_bufB = bufB;

  gpio_set_function(pin_, GPIO_FUNC_PWM);
  pwm_config cfg = pwm_get_default_config();
  pwm_config_set_wrap(&cfg, kWrapSteps - 1);
  pwm_config_set_clkdiv_int(&cfg, kPwmDivider);
  pwm_init(slice_, &cfg, false);
  pwm_set_chan_level(slice_, channelB_ ? PWM_CHAN_B : PWM_CHAN_A, kCenter);
  pwm_set_enabled(slice_, true);

  g_engine = this;
  if (g_chA < 0) g_chA = dma_claim_unused_channel(true);
  if (g_chB < 0) g_chB = dma_claim_unused_channel(true);

  dma_channel_config ca = dma_channel_get_default_config(g_chA);
  channel_config_set_transfer_data_size(&ca, DMA_SIZE_32);
  channel_config_set_read_increment(&ca, true);
  channel_config_set_write_increment(&ca, false);
  channel_config_set_dreq(&ca, PWM_DREQ_NUM(slice_));
  channel_config_set_chain_to(&ca, g_chB);

  dma_channel_config cb = dma_channel_get_default_config(g_chB);
  channel_config_set_transfer_data_size(&cb, DMA_SIZE_32);
  channel_config_set_read_increment(&cb, true);
  channel_config_set_write_increment(&cb, false);
  channel_config_set_dreq(&cb, PWM_DREQ_NUM(slice_));
  channel_config_set_chain_to(&cb, g_chA);

  dma_channel_set_irq0_enabled(g_chA, true);
  dma_channel_set_irq0_enabled(g_chB, true);
  irq_set_exclusive_handler(DMA_IRQ_0, dmaIsr);
  irq_set_enabled(DMA_IRQ_0, true);

  dma_channel_configure(g_chA, &ca, &pwm_hw->slice[slice_].cc, bufA, kBlock, false);
  dma_channel_configure(g_chB, &cb, &pwm_hw->slice[slice_].cc, bufB, kBlock, false);
  dma_channel_start(g_chA);
}

bool AudioEngine::attachSecondOutput(uint8_t pin) {
  if (pwm_gpio_to_slice_num(pin) != slice_) return false;
  const bool b = pwm_gpio_to_channel(pin) == PWM_CHAN_B;
  if (b == channelB_) return false;   // that is the channel the speaker is on
  gpio_set_function(pin, GPIO_FUNC_PWM);
  pwm_set_chan_level(slice_, b ? PWM_CHAN_B : PWM_CHAN_A, kCenter);
  second_ = static_cast<int8_t>(pin);
  return true;
}

uint32_t AudioEngine::compareWord() const { return pwm_hw->slice[slice_].cc; }

void AudioEngine::setVolume(uint8_t percent) { mixer_.setVolume(percent); }

void AudioEngine::setTrim(Out out, uint16_t percent) {
  const uint8_t mask = static_cast<uint8_t>(out);
  if (mask & static_cast<uint8_t>(Out::Speaker)) speakerTrim_ = percent;
  if (mask & static_cast<uint8_t>(Out::Buzzer)) buzzerTrim_ = percent;
}

uint16_t AudioEngine::trim(Out out) const {
  if (out == Out::Buzzer) return buzzerTrim_;
  if (out == Out::Speaker) return speakerTrim_;
  return 0;
}

void AudioEngine::setVoice(uint8_t voice, uint16_t hz, uint8_t volume, Wave wave) {
  if (voice >= kVoices) return;
  VoiceMemo& m = memo_[voice];
  if (m.hz == hz && (hz == 0 || (m.volume == volume && m.wave == wave))) return;
  m.hz = hz;
  m.volume = volume;
  m.wave = wave;
  if (hz == 0) {
    mixer_.noteOff(voice);
  } else {
    mixer_.noteOn(voice, hz, volume, wave);
  }
}

uint16_t AudioEngine::level() const {
  const uint32_t cc = pwm_hw->slice[slice_].cc;
  return static_cast<uint16_t>(channelB_ ? (cc >> 16) & 0xFFFF : cc & 0xFFFF);
}

// Watches the PWM counter roll over, which is the one true statement about the
// speed it is running at. The configured divider and wrap are what we *asked*
// for; this is what the hardware is doing.
uint32_t AudioEngine::measuredPwmHz(uint32_t windowUs) const {
  uint32_t wraps = 0;
  uint32_t prev = pwm_hw->slice[slice_].ctr & 0xFFFF;
  const uint32_t t0 = micros();
  while (micros() - t0 < windowUs) {
    const uint32_t now = pwm_hw->slice[slice_].ctr & 0xFFFF;
    if (now < prev) ++wraps;
    prev = now;
  }
  const uint32_t elapsed = micros() - t0;
  return elapsed == 0 ? 0 : static_cast<uint32_t>((uint64_t)wraps * 1000000u / elapsed);
}

void AudioEngine::describe(char* out, size_t size) const {
  const uint32_t sys = clock_get_hz(clk_sys);
  const uint32_t div = pwm_hw->slice[slice_].div;
  const uint32_t top = pwm_hw->slice[slice_].top;
  const uint32_t csr = pwm_hw->slice[slice_].csr;
  const uint32_t divi = div >> 4;
  const uint32_t divf = div & 0xF;
  snprintf(out, size, "slice=%u chan=%c sys=%lu div=%lu.%u top=%lu cc=%lu csr=%lu",
           static_cast<unsigned>(slice_), channelB_ ? 'B' : 'A', static_cast<unsigned long>(sys),
           static_cast<unsigned long>(divi), static_cast<unsigned>(divf),
           static_cast<unsigned long>(top), static_cast<unsigned long>(level()),
           static_cast<unsigned long>(csr));
}

bool AudioEngine::running() const {
  return g_chA >= 0 && dma_channel_is_busy(g_chA);
}

// A streamed track joins the speaker's half here, before the trim, so the two
// output trims and the master volume move a WAV and a note by the same amounts.
// The fade is one block long (7.9 ms): long enough that starting, pausing and a
// starved ring are ramps rather than steps, short enough that a pause is heard
// as a pause. With 256 samples and a step of one per sample the ramp is
// complete in one refill by construction.
void AudioEngine::addStream(uint32_t count) {
  if (ring_ == nullptr) return;
  // Nothing on, nothing fading: the block's own work is not worth doing 125
  // times a second for silence.
  if (!streamOn_ && streamGain_ == 0) return;
  // While the fade-out is still running the samples keep coming out, so a pause
  // is a ramp to silence rather than a block cut in half.
  const uint32_t got = (streamOn_ || streamGain_ > 0) ? ring_->pop(pcm_, count) : 0;
  if (streamOn_ && got < count) ++underruns_;
  // The fade follows whether the stream is *on*, not whether this block got
  // samples: tied to the samples, an empty ring dropped the gain to zero and
  // the next full block ramped it back, which is a click every time the card
  // drew breath.
  const uint16_t target = streamOn_ ? 256 : 0;
  uint32_t g = streamGain_;
  for (uint32_t i = 0; i < count; ++i) {
    if (g < target) ++g;
    else if (g > target) --g;
    pcm_[i] = (i < got) ? static_cast<int16_t>((static_cast<int32_t>(pcm_[i]) * g) >> 8) : 0;
  }
  streamGain_ = static_cast<uint16_t>(g);
  mixStream(samples_, pcm_, count, mixer_.volume());
}

void AudioEngine::refill(uint32_t* dest, uint32_t count) {
  if (count > 256) count = 256;
  const uint32_t spShift = channelB_ ? 16 : 0;
  const uint32_t bzShift = channelB_ ? 0 : 16;
  if (second_ < 0) {
    // One output: the mix is the speaker's, exactly as before.
    mixer_.mix(samples_, count);
    addStream(count);
    const uint16_t spTrim = speakerTrim_;
    for (uint32_t i = 0; i < count; ++i) {
      // Silence must land exactly on the centre, so an idle engine writes a
      // constant and the pin simply holds 50 %: no carrier, no hum, no DC step.
      dest[i] = static_cast<uint32_t>(pwmLevel(trimSample(samples_[i], spTrim))) << spShift;
    }
    ++blocksFilled_;
    return;
  }
  // Two outputs, two different mixes in one word: channel A's compare in the
  // lower 16 bits, channel B's in the upper 16. The speaker gets what is routed
  // to it, the buzzer gets what is routed to that - so a beep and a tune do not
  // have to be the same sound. Each half carries its own trim.
  mixer_.mixTwo(samples_, buzzSamples_, count);
  addStream(count);
  // One read per block, not per sample: the trims are set by hand and a block is
  // 8 ms, so nothing is heard in the difference and the loop stays cheap.
  const uint16_t spTrim = speakerTrim_;
  const uint16_t bzTrim = buzzerTrim_;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t sp = static_cast<uint32_t>(pwmLevel(trimSample(samples_[i], spTrim)));
    const uint32_t bz = static_cast<uint32_t>(pwmLevel(trimSample(buzzSamples_[i], bzTrim)));
    dest[i] = (sp << spShift) | (bz << bzShift);
  }
  ++blocksFilled_;
}

void AudioEngine::setRoute(uint8_t voice, Out out) {
  if (voice >= kVoices) return;
  // Without the second output there is nowhere to route to: fold everything
  // back onto the speaker rather than losing a sound to an unwired pin.
  mixer_.setRoute(voice, second_ >= 0 ? out : Out::Speaker);
}

uint32_t AudioEngine::isrCount() const { return g_isrCount; }
uint32_t AudioEngine::spuriousIrqs() const { return g_spurious; }

void AudioEngine::play(Sfx sfx) {
  uint8_t count = 0;
  const Note* notes = sfxNotes(sfx, count);
  if (notes == nullptr || count == 0) return;
  sfx_ = sfx;
  notes_ = notes;
  count_ = count;
  durationMs_ = durationMs(notes, count);
  startMs_ = millis();
  busy_ = true;
  hz_ = 0;   // force the first note on the next tick
}

void AudioEngine::stop() {
  if (busy_) {
    mixer_.noteOff(0);
    mixer_.noteOff(1);
    mixer_.noteOff(2);
  }
  busy_ = false;
  hz_ = 0;
  notes_ = nullptr;
  count_ = 0;
}

bool AudioEngine::tick(uint32_t nowMicros) {
  (void)nowMicros;
  if (!busy_) return false;

  const uint32_t elapsed = millis() - startMs_;
  if (elapsed >= durationMs_) {
    stop();
    return false;
  }
  const uint16_t hz = frequencyAt(notes_, count_, elapsed);
  if (hz != hz_) {
    hz_ = hz;
    if (hz == 0) {
      mixer_.noteOff(0);
    } else {
      const SfxStyle style = sfxStyle(sfx_);
      mixer_.noteOn(0, hz, style.volume, style.wave);
    }
  }
  return true;
}

}  // namespace hal
}  // namespace tama
