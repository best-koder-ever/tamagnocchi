#include "protocol.h"

namespace tama {
namespace proto {
namespace {

void write16(uint8_t* out, uint16_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFF);
  out[1] = static_cast<uint8_t>(value >> 8);
}

void writeS16(uint8_t* out, int16_t value) {
  write16(out, static_cast<uint16_t>(value));
}

void write32(uint8_t* out, uint32_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFF);
  out[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  out[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
  out[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

uint16_t read16(const uint8_t* in) {
  return static_cast<uint16_t>(in[0] | (static_cast<uint16_t>(in[1]) << 8));
}

int16_t readS16(const uint8_t* in) { return static_cast<int16_t>(read16(in)); }

uint32_t read32(const uint8_t* in) {
  return static_cast<uint32_t>(in[0]) |
         (static_cast<uint32_t>(in[1]) << 8) |
         (static_cast<uint32_t>(in[2]) << 16) |
         (static_cast<uint32_t>(in[3]) << 24);
}

bool matches(const Decoder& frame, MsgType type, uint8_t expectedLength) {
  return frame.type() == type && frame.length() == expectedLength;
}

}  // namespace

uint8_t crc8(uint8_t crc, uint8_t data) {
  crc ^= data;
  for (uint8_t bit = 0; bit < 8; ++bit) {
    crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x07)
                       : static_cast<uint8_t>(crc << 1);
  }
  return crc;
}

size_t encode(MsgType type, uint8_t seq, const uint8_t* payload, uint8_t length,
              uint8_t* out, size_t outSize) {
  if (out == nullptr) return 0;
  if (length > kMaxPayload) return 0;
  if (payload == nullptr && length > 0) return 0;

  const size_t total = 6 + length;
  if (outSize < total) return 0;

  const uint8_t typeByte = static_cast<uint8_t>(
      (kVersion << 4) | (static_cast<uint8_t>(type) & 0x0F));

  out[0] = kSync1;
  out[1] = kSync2;
  out[2] = typeByte;
  out[3] = seq;
  out[4] = length;

  uint8_t crc = 0;
  crc = crc8(crc, typeByte);
  crc = crc8(crc, seq);
  crc = crc8(crc, length);
  for (uint8_t i = 0; i < length; ++i) {
    out[5 + i] = payload[i];
    crc = crc8(crc, payload[i]);
  }
  out[5 + length] = crc;

  return total;
}

bool Decoder::push(uint8_t byte) {
  switch (state_) {
    case State::Sync1:
      if (byte == kSync1) state_ = State::Sync2;
      return false;

    case State::Sync2:
      if (byte == kSync2) {
        state_ = State::Header;
        headerIndex_ = 0;
      } else if (byte != kSync1) {
        state_ = State::Sync1;
      }
      return false;

    case State::Header: {
      header_[headerIndex_++] = byte;
      if (headerIndex_ < 3) return false;

      const uint8_t typeByte = header_[0];
      const uint8_t typeValue = static_cast<uint8_t>(typeByte & 0x0F);
      if ((typeByte >> 4) != kVersion || typeValue < 1 || typeValue > 8) {
        reset();
        return false;
      }

      seq_ = header_[1];
      length_ = header_[2];
      if (length_ > kMaxPayload) {
        reset();
        return false;
      }

      type_ = static_cast<MsgType>(typeValue);
      crc_ = 0;
      crc_ = crc8(crc_, header_[0]);
      crc_ = crc8(crc_, header_[1]);
      crc_ = crc8(crc_, header_[2]);
      offset_ = 0;
      state_ = (length_ == 0) ? State::Check : State::Payload;
      return false;
    }

    case State::Payload:
      payload_[offset_++] = byte;
      crc_ = crc8(crc_, byte);
      if (offset_ >= length_) state_ = State::Check;
      return false;

    case State::Check: {
      const bool valid = (byte == crc_);
      if (valid) {
        // Keep the decoded fields readable; the next header overwrites them.
        state_ = State::Sync1;
        headerIndex_ = 0;
        offset_ = 0;
      } else {
        reset();
      }
      return valid;
    }
  }
  return false;
}

void Decoder::reset() {
  state_ = State::Sync1;
  headerIndex_ = 0;
  offset_ = 0;
  length_ = 0;
  seq_ = 0;
  crc_ = 0;
}

// ---- encoders -------------------------------------------------------------

size_t encodeHello(const Hello& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[3];
  payload[0] = msg.version;
  write16(payload + 1, msg.capabilities);
  return encode(MsgType::Hello, seq, payload, 3, out, size);
}

size_t encodePetState(const PetState& msg, uint8_t seq, uint8_t* out,
                      size_t size) {
  uint8_t payload[10];
  payload[0] = msg.mood;
  payload[1] = msg.hunger;
  payload[2] = msg.joy;
  payload[3] = msg.power;
  payload[4] = msg.hp;
  payload[5] = msg.flags;
  write32(payload + 6, msg.ageSeconds);
  return encode(MsgType::PetState, seq, payload, 10, out, size);
}

size_t encodeImu(const Imu& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[12];
  writeS16(payload + 0, msg.ax);
  writeS16(payload + 2, msg.ay);
  writeS16(payload + 4, msg.az);
  writeS16(payload + 6, msg.gx);
  writeS16(payload + 8, msg.gy);
  writeS16(payload + 10, msg.gz);
  return encode(MsgType::Imu, seq, payload, 12, out, size);
}

size_t encodeEnv(const Env& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[10];
  writeS16(payload + 0, msg.temperatureCenti);
  write16(payload + 2, msg.humidityDeci);
  write32(payload + 4, msg.pressurePa);
  write16(payload + 8, msg.lux);
  return encode(MsgType::Env, seq, payload, 10, out, size);
}

size_t encodeTime(uint32_t epochSeconds, uint8_t seq, uint8_t* out,
                  size_t size) {
  uint8_t payload[4];
  write32(payload, epochSeconds);
  return encode(MsgType::Time, seq, payload, 4, out, size);
}

size_t encodeEvent(const Event& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[3];
  payload[0] = msg.id;
  writeS16(payload + 1, msg.value);
  return encode(MsgType::Event, seq, payload, 3, out, size);
}

size_t encodeCmd(const Cmd& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[3];
  payload[0] = msg.id;
  writeS16(payload + 1, msg.param);
  return encode(MsgType::Cmd, seq, payload, 3, out, size);
}

size_t encodeAck(const Ack& msg, uint8_t seq, uint8_t* out, size_t size) {
  uint8_t payload[2];
  payload[0] = msg.ackedType;
  payload[1] = msg.ackedSeq;
  return encode(MsgType::Ack, seq, payload, 2, out, size);
}

// ---- decoders -------------------------------------------------------------

bool decodeHello(const Decoder& frame, Hello& out) {
  if (!matches(frame, MsgType::Hello, 3)) return false;
  const uint8_t* payload = frame.payload();
  out.version = payload[0];
  out.capabilities = read16(payload + 1);
  return true;
}

bool decodePetState(const Decoder& frame, PetState& out) {
  if (!matches(frame, MsgType::PetState, 10)) return false;
  const uint8_t* payload = frame.payload();
  out.mood = payload[0];
  out.hunger = payload[1];
  out.joy = payload[2];
  out.power = payload[3];
  out.hp = payload[4];
  out.flags = payload[5];
  out.ageSeconds = read32(payload + 6);
  return true;
}

bool decodeImu(const Decoder& frame, Imu& out) {
  if (!matches(frame, MsgType::Imu, 12)) return false;
  const uint8_t* payload = frame.payload();
  out.ax = readS16(payload + 0);
  out.ay = readS16(payload + 2);
  out.az = readS16(payload + 4);
  out.gx = readS16(payload + 6);
  out.gy = readS16(payload + 8);
  out.gz = readS16(payload + 10);
  return true;
}

bool decodeEnv(const Decoder& frame, Env& out) {
  if (!matches(frame, MsgType::Env, 10)) return false;
  const uint8_t* payload = frame.payload();
  out.temperatureCenti = readS16(payload + 0);
  out.humidityDeci = read16(payload + 2);
  out.pressurePa = read32(payload + 4);
  out.lux = read16(payload + 8);
  return true;
}

bool decodeTime(const Decoder& frame, uint32_t& epochSeconds) {
  if (!matches(frame, MsgType::Time, 4)) return false;
  epochSeconds = read32(frame.payload());
  return true;
}

bool decodeEvent(const Decoder& frame, Event& out) {
  if (!matches(frame, MsgType::Event, 3)) return false;
  out.id = frame.payload()[0];
  out.value = readS16(frame.payload() + 1);
  return true;
}

bool decodeCmd(const Decoder& frame, Cmd& out) {
  if (!matches(frame, MsgType::Cmd, 3)) return false;
  out.id = frame.payload()[0];
  out.param = readS16(frame.payload() + 1);
  return true;
}

bool decodeAck(const Decoder& frame, Ack& out) {
  if (!matches(frame, MsgType::Ack, 2)) return false;
  out.ackedType = frame.payload()[0];
  out.ackedSeq = frame.payload()[1];
  return true;
}

}  // namespace proto
}  // namespace tama
