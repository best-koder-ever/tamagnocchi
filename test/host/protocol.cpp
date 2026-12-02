// Host-side tests for the binary link protocol.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/protocol.cpp test/host/protocol.cpp -o protocol_test
//   ./protocol_test
#include <cstdio>
#include <cstring>

#include "protocol.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (condition) {
    std::printf("ok   %s\n", what);
  } else {
    ++failures;
    std::printf("FAIL %s\n", what);
  }
}

// Feeds a whole frame and returns the decoder's final verdict.
bool feed(tama::proto::Decoder& decoder, const uint8_t* data, size_t length) {
  bool ready = false;
  for (size_t i = 0; i < length; ++i) {
    ready = decoder.push(data[i]);
  }
  return ready;
}

void testCrc() {
  const char* input = "123456789";
  uint8_t crc = 0;
  for (const char* p = input; *p; ++p) {
    crc = tama::proto::crc8(crc, static_cast<uint8_t>(*p));
  }
  check(crc == 0xF4, "CRC-8 check value for \"123456789\" is 0xF4");
  check(tama::proto::crc8(0, 0x00) == 0x00, "CRC of zero byte with zero init");
}

void testFrameLayout() {
  uint8_t frame[tama::proto::kMaxFrame];
  const uint8_t payload[2] = {0x11, 0x22};
  const size_t length =
      tama::proto::encode(tama::proto::MsgType::Event, 7, payload, 2, frame,
                          sizeof(frame));

  check(length == 8, "8-byte frame for a 2-byte payload");
  check(frame[0] == 0xA5 && frame[1] == 0x5A, "sync bytes present");
  check((frame[2] >> 4) == 1, "version nibble is 1");
  check((frame[2] & 0x0F) == 6, "type nibble is Event (6)");
  check(frame[3] == 7, "sequence preserved");
  check(frame[4] == 2, "length preserved");
  check(frame[5] == 0x11 && frame[6] == 0x22, "payload bytes in order");
}

void testRejects() {
  uint8_t frame[tama::proto::kMaxFrame];

  check(tama::proto::encode(tama::proto::MsgType::Event, 1, nullptr, 0, nullptr,
                            0) == 0,
        "null output rejected");
  check(tama::proto::encode(tama::proto::MsgType::Event, 1, nullptr, 5, frame,
                            sizeof(frame)) == 0,
        "null payload with non-zero length rejected");
  check(tama::proto::encode(tama::proto::MsgType::Event, 1, nullptr, 0, frame,
                            5) == 0,
        "undersized buffer rejected");

  uint8_t big[tama::proto::kMaxPayload + 1] = {0};
  check(tama::proto::encode(tama::proto::MsgType::Event, 1, big,
                            tama::proto::kMaxPayload + 1, frame,
                            sizeof(frame)) == 0,
        "oversized payload rejected");
}

void testPetStateRoundTrip() {
  tama::proto::PetState state;
  state.mood = 3;
  state.hunger = 42;
  state.joy = 88;
  state.power = 71;
  state.hp = 99;
  state.flags = 0x05;
  state.ageSeconds = 0x12345678;

  uint8_t frame[tama::proto::kMaxFrame];
  const size_t length =
      tama::proto::encodePetState(state, 9, frame, sizeof(frame));
  check(length == 16, "PET_STATE frame is 16 bytes");

  tama::proto::Decoder decoder;
  check(feed(decoder, frame, length), "PET_STATE frame decodes");
  check(decoder.seq() == 9, "sequence survives");

  tama::proto::PetState decoded;
  check(tama::proto::decodePetState(decoder, decoded), "payload type matches");
  check(decoded.mood == 3 && decoded.hunger == 42 && decoded.joy == 88 &&
            decoded.power == 71 && decoded.hp == 99 && decoded.flags == 0x05,
        "stat fields round-trip");
  check(decoded.ageSeconds == 0x12345678, "age round-trips little-endian");

  uint32_t epoch = 0;
  check(!tama::proto::decodeTime(decoder, epoch),
        "decoding as the wrong type fails");
}

void testImuRoundTrip() {
  tama::proto::Imu imu;
  imu.ax = -1000;
  imu.ay = 2000;
  imu.az = -32768;
  imu.gx = 32767;
  imu.gy = -1;
  imu.gz = 0;

  uint8_t frame[tama::proto::kMaxFrame];
  const size_t length = tama::proto::encodeImu(imu, 1, frame, sizeof(frame));
  check(length == 18, "IMU frame is 18 bytes");

  tama::proto::Decoder decoder;
  check(feed(decoder, frame, length), "IMU frame decodes");

  tama::proto::Imu decoded;
  check(tama::proto::decodeImu(decoder, decoded), "IMU payload type matches");
  check(decoded.ax == -1000 && decoded.ay == 2000 && decoded.az == -32768 &&
            decoded.gx == 32767 && decoded.gy == -1 && decoded.gz == 0,
        "signed IMU values round-trip");
}

void testEnvAndTime() {
  tama::proto::Env env;
  env.temperatureCenti = -1234;
  env.humidityDeci = 654;
  env.pressurePa = 101325;
  env.lux = 500;

  uint8_t frame[tama::proto::kMaxFrame];
  size_t length = tama::proto::encodeEnv(env, 2, frame, sizeof(frame));
  check(length == 16, "ENV frame is 16 bytes");

  tama::proto::Decoder decoder;
  check(feed(decoder, frame, length), "ENV frame decodes");
  tama::proto::Env decoded;
  check(tama::proto::decodeEnv(decoder, decoded), "ENV payload type matches");
  check(decoded.temperatureCenti == -1234 && decoded.humidityDeci == 654 &&
            decoded.pressurePa == 101325 && decoded.lux == 500,
        "environment values round-trip");

  length = tama::proto::encodeTime(1764688000UL, 3, frame, sizeof(frame));
  check(length == 10, "TIME frame is 10 bytes");
  check(feed(decoder, frame, length), "TIME frame decodes");
  uint32_t epoch = 0;
  check(tama::proto::decodeTime(decoder, epoch), "TIME payload type matches");
  check(epoch == 1764688000UL, "epoch round-trips");
}

void testSmallMessages() {
  uint8_t frame[tama::proto::kMaxFrame];
  tama::proto::Decoder decoder;

  tama::proto::Hello hello;
  hello.version = 1;
  hello.capabilities = 0x0F0F;
  size_t length = tama::proto::encodeHello(hello, 0, frame, sizeof(frame));
  check(feed(decoder, frame, length), "HELLO decodes");
  tama::proto::Hello helloOut;
  check(tama::proto::decodeHello(decoder, helloOut) &&
            helloOut.capabilities == 0x0F0F,
        "HELLO capabilities round-trip");

  tama::proto::Event event;
  event.id = 7;
  event.value = -300;
  length = tama::proto::encodeEvent(event, 1, frame, sizeof(frame));
  check(feed(decoder, frame, length), "EVENT decodes");
  tama::proto::Event eventOut;
  check(tama::proto::decodeEvent(decoder, eventOut) && eventOut.id == 7 &&
            eventOut.value == -300,
        "EVENT values round-trip");

  tama::proto::Cmd cmd;
  cmd.id = 2;
  cmd.param = 1234;
  length = tama::proto::encodeCmd(cmd, 1, frame, sizeof(frame));
  check(feed(decoder, frame, length), "CMD decodes");
  tama::proto::Cmd cmdOut;
  check(tama::proto::decodeCmd(decoder, cmdOut) && cmdOut.param == 1234,
        "CMD values round-trip");

  tama::proto::Ack ack;
  ack.ackedType = 2;
  ack.ackedSeq = 44;
  length = tama::proto::encodeAck(ack, 1, frame, sizeof(frame));
  check(feed(decoder, frame, length), "ACK decodes");
  tama::proto::Ack ackOut;
  check(tama::proto::decodeAck(decoder, ackOut) && ackOut.ackedSeq == 44,
        "ACK values round-trip");
}

void testCorruptionAndResync() {
  uint8_t frame[tama::proto::kMaxFrame];
  const uint8_t payload[4] = {1, 2, 3, 4};
  const size_t length = tama::proto::encode(tama::proto::MsgType::Event, 5,
                                            payload, 4, frame, sizeof(frame));

  uint8_t corrupted[tama::proto::kMaxFrame];
  memcpy(corrupted, frame, length);
  corrupted[6] ^= 0xFF;

  tama::proto::Decoder decoder;
  check(!feed(decoder, corrupted, length), "payload corruption is rejected");
  check(feed(decoder, frame, length),
        "decoder recovers on the next good frame");

  tama::proto::Decoder prefixed;
  const uint8_t garbage[7] = {0x00, 0xFF, 0xA5, 0x11, 0x22, 0x33, 0x44};
  for (uint8_t byte : garbage) {
    prefixed.push(byte);
  }
  check(feed(prefixed, frame, length), "decoder resyncs after garbage");

  tama::proto::Decoder truncated;
  for (size_t i = 0; i + 1 < length; ++i) {
    truncated.push(frame[i]);
  }
  check(!truncated.push(0x00), "truncated frame does not decode");
}

void testRepeatedFrames() {
  uint8_t frame[tama::proto::kMaxFrame];
  tama::proto::Decoder decoder;

  for (uint8_t seq = 0; seq < 5; ++seq) {
    const size_t length =
        tama::proto::encodeTime(1000 + seq, seq, frame, sizeof(frame));
    if (!feed(decoder, frame, length)) {
      check(false, "consecutive frames all decode");
      return;
    }
    uint32_t epoch = 0;
    if (!tama::proto::decodeTime(decoder, epoch) ||
        epoch != static_cast<uint32_t>(1000 + seq) || decoder.seq() != seq) {
      check(false, "consecutive frames keep their sequence numbers");
      return;
    }
  }
  check(true, "consecutive frames all decode");
  check(true, "consecutive frames keep their sequence numbers");
}

}  // namespace

int main() {
  testCrc();
  testFrameLayout();
  testRejects();
  testPetStateRoundTrip();
  testImuRoundTrip();
  testEnvAndTime();
  testSmallMessages();
  testCorruptionAndResync();
  testRepeatedFrames();

  if (failures == 0) {
    std::printf("\nAll checks passed.\n");
    return 0;
  }
  std::printf("\n%d check(s) failed.\n", failures);
  return 1;
}
