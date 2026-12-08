// Checks the lfs/stfs/frsp conversions in rex/ppc/context.h: with flush-to-zero
// on or off and in every rounding mode they must give the IEEE-mode result bit
// for bit, because the generated code no longer switches to IEEE mode for them.
#include <rex/ppc/context.h>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#if !defined(__aarch64__)
int main() {
  std::puts("fp_convert: aarch64 only, skipped");
  return 0;
}
#else

namespace {

using Platform = rex::platform::FPSCRPlatform;

int failures = 0;

uint64_t ReadFpcr() {
  uint64_t v;
  __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
  return v;
}

void WriteFpcr(uint64_t v) { __asm__ __volatile__("msr fpcr, %0" : : "r"(v) : "memory"); }

// References run with FZ cleared, in asm so the compiler cannot fold or move them.
uint64_t RefSingleToDouble(uint32_t bits, uint64_t ieee_fpcr) {
  const uint64_t saved = ReadFpcr();
  WriteFpcr(ieee_fpcr);
  double out;
  __asm__ __volatile__("fcvt %d0, %s1" : "=w"(out) : "w"(std::bit_cast<float>(bits)));
  WriteFpcr(saved);
  return std::bit_cast<uint64_t>(out);
}

uint32_t RefDoubleToSingle(uint64_t bits, uint64_t ieee_fpcr) {
  const uint64_t saved = ReadFpcr();
  WriteFpcr(ieee_fpcr);
  float out;
  __asm__ __volatile__("fcvt %s0, %d1" : "=w"(out) : "w"(std::bit_cast<double>(bits)));
  WriteFpcr(saved);
  return std::bit_cast<uint32_t>(out);
}

// The helpers run in the mode under test; the asm keeps the input opaque.
[[gnu::noinline]] uint64_t RunSingleToDouble(uint32_t bits) {
  __asm__ __volatile__("" : "+r"(bits));
  return std::bit_cast<uint64_t>(rex::ppc::SingleToDouble(bits));
}

[[gnu::noinline]] uint32_t RunDoubleToSingle(uint64_t bits) {
  __asm__ __volatile__("" : "+r"(bits));
  return std::bit_cast<uint32_t>(rex::ppc::DoubleToSingle(std::bit_cast<double>(bits)));
}

[[gnu::noinline]] uint64_t RunRoundToSingle(uint64_t bits) {
  __asm__ __volatile__("" : "+r"(bits));
  return std::bit_cast<uint64_t>(rex::ppc::RoundToSingle(std::bit_cast<double>(bits)));
}

std::vector<uint32_t> SingleInputs() {
  std::vector<uint32_t> v = {0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007FFFFF, 0x807FFFFF,
                             0x00400000, 0x00800000, 0x80800000, 0x3F800000, 0x7F7FFFFF, 0x7F800000,
                             0xFF800000, 0x7FC00000, 0x7F800001, 0xFFFFFFFF};
  std::mt19937 rng(1);
  for (int i = 0; i < 200000; ++i) v.push_back(rng());
  for (int i = 0; i < 50000; ++i) v.push_back(rng() & 0x807FFFFF);  // denormals
  return v;
}

std::vector<uint64_t> DoubleInputs() {
  std::vector<uint64_t> v = {0x0000000000000000, 0x8000000000000000, 0x0000000000000001,
                             0x800FFFFFFFFFFFFF, 0x0010000000000000, 0x3FF0000000000000,
                             0x7FEFFFFFFFFFFFFF, 0x7FF0000000000000, 0x7FF8000000000000,
                             0x7FF0000000000001, 0x3810000000000000,  // 2^-126
                             0x380FFFFFFFFFFFFF, 0x380FFFFFF0000000, 0x36A0000000000000,
                             0x369FFFFFFFFFFFFF, 0x3690000000000000};
  std::mt19937_64 rng(2);
  for (int i = 0; i < 200000; ++i) v.push_back(rng());
  // Exponents around the single denormal range, where flush-to-zero matters.
  for (int i = 0; i < 200000; ++i) {
    const uint64_t exp = 1023 - 160 + rng() % 40;
    v.push_back((rng() & 0x800FFFFFFFFFFFFFull) | (exp << 52));
  }
  for (int i = 0; i < 20000; ++i) v.push_back(rng() & 0x800FFFFFFFFFFFFFull);  // denormals
  return v;
}

void CheckMode(uint64_t base_fpcr, bool flush, uint32_t round, const std::vector<uint32_t>& singles,
               const std::vector<uint64_t>& doubles) {
  const uint64_t rmode = uint64_t(round) << Platform::RoundShift;
  const uint64_t ieee =
      (base_fpcr & ~uint64_t(Platform::FlushMask | Platform::RoundMaskVal)) | rmode;
  const uint64_t mode = flush ? (ieee | Platform::FlushMask) : ieee;
  int bad = 0;
  WriteFpcr(mode);
  for (uint32_t s : singles) {
    const uint64_t got = RunSingleToDouble(s);
    if (got != RefSingleToDouble(s, ieee) && bad++ < 3)
      std::fprintf(stderr, "SingleToDouble(%08X) fz=%d rm=%u -> %016llX\n", s, flush, round,
                   (unsigned long long)got);
  }
  for (uint64_t d : doubles) {
    const uint32_t got = RunDoubleToSingle(d);
    const uint32_t want = RefDoubleToSingle(d, ieee);
    if (got != want && bad++ < 3)
      std::fprintf(stderr, "DoubleToSingle(%016llX) fz=%d rm=%u -> %08X want %08X\n",
                   (unsigned long long)d, flush, round, got, want);
    const uint64_t round_got = RunRoundToSingle(d);
    if (round_got != RefSingleToDouble(want, ieee) && bad++ < 3)
      std::fprintf(stderr, "RoundToSingle(%016llX) fz=%d rm=%u\n", (unsigned long long)d, flush,
                   round);
  }
  const bool mode_kept = ReadFpcr() == mode;
  WriteFpcr(base_fpcr);
  if (!mode_kept) {
    std::fprintf(stderr, "FPCR changed by the helpers (fz=%d rm=%u)\n", flush, round);
    ++failures;
  }
  if (bad) {
    std::fprintf(stderr, "FAIL: %d mismatches (fz=%d rm=%u)\n", bad, flush, round);
    ++failures;
  }
}

}  // namespace

int main() {
  const uint64_t base = ReadFpcr();
  const auto singles = SingleInputs();
  const auto doubles = DoubleInputs();
  for (bool flush : {false, true})
    for (uint32_t round = 0; round < 4; ++round) CheckMode(base, flush, round, singles, doubles);
  if (failures) return 1;
  std::puts("fp_convert: ok");
  return 0;
}

#endif
