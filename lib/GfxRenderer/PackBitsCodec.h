#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace gfx {
namespace packbits {

// Apple/TIFF PackBits RLE codec for 1-bit monochrome framebuffers and cover strips.
// Header byte n (int8_t):
//   0..127   -> copy next (n + 1) literal bytes
//  -127..-1  -> repeat next single byte (1 - n) times (2..128)
//  -128      -> no-op (ignored on decode)

inline size_t encodedSize(const uint8_t* src, const size_t len) {
  if (!src || len == 0) return 0;

  size_t out = 0;
  size_t i = 0;
  while (i < len) {
    size_t run = 1;
    while (i + run < len && run < 128 && src[i + run] == src[i]) {
      ++run;
    }
    if (run >= 3) {
      out += 2;
      i += run;
    } else {
      const size_t litStart = i;
      ++i;
      while (i < len && (i - litStart) < 128) {
        if (i + 2 < len && src[i] == src[i + 1] && src[i] == src[i + 2]) {
          break;
        }
        ++i;
      }
      out += 1 + (i - litStart);
    }
  }
  return out;
}

inline size_t encode(const uint8_t* src, const size_t len, uint8_t* dst, const size_t dstCap) {
  if (!src || !dst || len == 0) return 0;

  size_t out = 0;
  size_t i = 0;
  while (i < len) {
    size_t run = 1;
    while (i + run < len && run < 128 && src[i + run] == src[i]) {
      ++run;
    }
    if (run >= 3) {
      if (out + 2 > dstCap) return 0;
      dst[out++] = static_cast<uint8_t>(257 - run);  // signed -(run - 1)
      dst[out++] = src[i];
      i += run;
    } else {
      const size_t litStart = i;
      ++i;
      while (i < len && (i - litStart) < 128) {
        if (i + 2 < len && src[i] == src[i + 1] && src[i] == src[i + 2]) {
          break;
        }
        ++i;
      }
      const size_t litLen = i - litStart;
      if (out + 1 + litLen > dstCap) return 0;
      dst[out++] = static_cast<uint8_t>(litLen - 1);
      memcpy(dst + out, src + litStart, litLen);
      out += litLen;
    }
  }
  return out;
}

inline bool decode(const uint8_t* src, const size_t srcLen, uint8_t* dst, const size_t dstLen) {
  if (!dst) return false;
  if (dstLen == 0) return srcLen == 0;
  if (!src || srcLen == 0) return false;

  size_t inPos = 0;
  size_t outPos = 0;
  while (inPos < srcLen && outPos < dstLen) {
    const int8_t header = static_cast<int8_t>(src[inPos++]);
    if (header == -128) {
      continue;  // no-op
    }
    if (header >= 0) {
      const size_t count = static_cast<size_t>(header) + 1;
      if (inPos + count > srcLen || outPos + count > dstLen) return false;
      memcpy(dst + outPos, src + inPos, count);
      inPos += count;
      outPos += count;
    } else {
      const size_t count = static_cast<size_t>(1 - header);
      if (inPos >= srcLen || outPos + count > dstLen) return false;
      const uint8_t val = src[inPos++];
      memset(dst + outPos, val, count);
      outPos += count;
    }
  }
  return outPos == dstLen && inPos == srcLen;
}

}  // namespace packbits
}  // namespace gfx
