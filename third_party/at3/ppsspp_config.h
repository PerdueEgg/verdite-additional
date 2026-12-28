// Stand-in for PPSSPP's configuration header (not part of PPSSPP).
#pragma once
#define PPSSPP_ARCH(x) (PPSSPP_ARCH_##x)
#define PPSSPP_ARCH_SSE2 1
#define PPSSPP_ARCH_AMD64 1
#define PPSSPP_ARCH_X86 0
#define PPSSPP_ARCH_ARM_NEON 0
#define PPSSPP_ARCH_ARM64_NEON 0
#define PPSSPP_ARCH_ARM64 0
#define PPSSPP_ARCH_ARM 0
#define PPSSPP_ARCH_64BIT 1
