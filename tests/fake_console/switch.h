// A made-up console, for tests/decoder.cpp only: nothing here is libounce's.
#pragma once
#include <cstdint>
#include <cstddef>
using u8 = uint8_t; using u32 = uint32_t; using u64 = uint64_t; using s64 = int64_t; using Result = u32;
#define R_FAILED(x) ((x) != 0)
#define R_SUCCEEDED(x) ((x) == 0)
#define KERNELRESULT(x) (Fake##x)
enum { FakeTimedOut = 0xEA01 };
