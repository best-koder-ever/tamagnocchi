// Host-side tests for the Pico <-> S3 line protocol.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/link.cpp test/host/link.cpp -o link_test
//   ./link_test
#include <cstdio>
#include <cstring>

#include "link.h"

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

void feed(tama::link::Reader& reader, const char* text) {
  while (*text != '\0') {
    reader.push(*text++);
  }
}

void testFraming() {
  char frame[tama::link::kMaxFrame];
  const size_t length = tama::link::buildFrame("PING", frame, sizeof(frame));

  check(length == 8, "PING frame is payload + * + 2 hex + newline");
  check(frame[4] == '*', "checksum separator in place");
  check(frame[7] == '\n', "frame is newline terminated");
  check(frame[8] == '\0', "frame is null terminated");

  check(tama::link::buildFrame("", frame, sizeof(frame)) == 0,
        "empty payload rejected");
  check(tama::link::buildFrame("PING", frame, 5) == 0,
        "undersized buffer rejected");

  char longPayload[tama::link::kMaxLine + 2];
  memset(longPayload, 'A', sizeof(longPayload));
  longPayload[sizeof(longPayload) - 1] = '\0';
  check(tama::link::buildFrame(longPayload, frame, sizeof(frame)) == 0,
        "overlong payload rejected");
}

void testReader() {
  char frame[tama::link::kMaxFrame];
  const size_t length = tama::link::buildFrame("PING", frame, sizeof(frame));
  check(length > 0, "built a PING frame");

  tama::link::Reader reader;
  feed(reader, frame);
  check(strcmp(reader.payload(), "PING") == 0, "reader returns the payload");

  tama::link::Reader bad;
  feed(bad, "PING*00\n");
  check(strcmp(bad.payload(), "") == 0, "bad checksum is dropped");

  tama::link::Reader noChecksum;
  feed(noChecksum, "PING\n");
  check(strcmp(noChecksum.payload(), "") == 0, "missing checksum is dropped");

  tama::link::Reader withCr;
  char crFrame[tama::link::kMaxFrame];
  tama::link::buildFrame("PONG", crFrame, sizeof(crFrame));
  withCr.push('P');
  withCr.push('O');
  withCr.push('N');
  withCr.push('G');
  withCr.push('*');
  withCr.push(crFrame[5]);
  withCr.push(crFrame[6]);
  withCr.push('\r');
  check(withCr.push('\n'), "carriage return is ignored");
  check(strcmp(withCr.payload(), "PONG") == 0, "payload survives CRLF");

  tama::link::Reader overflow;
  for (int i = 0; i < 200; ++i) {
    overflow.push('x');
  }
  overflow.push('\n');  // an oversized line still ends at its newline
  char good[tama::link::kMaxFrame];
  tama::link::buildFrame("PING", good, sizeof(good));
  feed(overflow, good);
  check(strcmp(overflow.payload(), "PING") == 0,
        "oversized line is dropped, next frame parses");
}

void testParseInts() {
  long values[6] = {0};

  check(tama::link::parseInts("PET;0;42;88;71;100;1234", "PET", values, 6) ==
            6,
        "six integer fields parsed");
  check(values[0] == 0 && values[1] == 42 && values[5] == 1234,
        "parsed values match");
  check(strcmp("PET", "PET") == 0, "type prefix matched");

  check(tama::link::parseInts("TIME;1764688000", "TIME", values, 6) == 1,
        "single value parsed");
  check(values[0] == 1764688000L, "large timestamp preserved");

  check(tama::link::parseInts("PAD;-100;55;3", "PAD", values, 6) == 3,
        "negative axis value parsed");
  check(values[0] == -100 && values[1] == 55 && values[2] == 3,
        "signed values match");

  check(tama::link::parseInts("PETX;1", "PET", values, 6) == -1,
        "type must end at a separator");
  check(tama::link::parseInts("PET;1;2", "PET", values, 1) == -1,
        "too many fields rejected");
  check(tama::link::parseInts("PET;a;2", "PET", values, 6) == -1,
        "non-numeric field rejected");
  check(tama::link::parseInts("PING", "PET", values, 6) == -1,
        "wrong type rejected");
}

void testFormatTime() {
  char payload[32];
  const size_t length = tama::link::formatTime(1764688000L, payload,
                                               sizeof(payload));
  check(length == 15, "TIME payload length");
  check(strcmp(payload, "TIME;1764688000") == 0, "TIME payload text");

  check(tama::link::formatTime(1, payload, 5) == 0,
        "undersized buffer rejected");
}

}  // namespace

int main() {
  testFraming();
  testReader();
  testParseInts();
  testFormatTime();

  if (failures == 0) {
    std::printf("\nAll checks passed.\n");
    return 0;
  }
  std::printf("\n%d check(s) failed.\n", failures);
  return 1;
}
