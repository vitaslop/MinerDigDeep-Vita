/* Hand-written FFmpeg config for the vendored xma2 decoder subset (no configure run): plain C, no asm, no threads. */
#ifndef XMA_FFMPEG_CONFIG_H
#define XMA_FFMPEG_CONFIG_H
#define FFMPEG_CONFIGURATION "vendored xma2 subset"
#define FFMPEG_LICENSE "LGPL version 2.1 or later"
#define CC_IDENT "gcc"
#define AV_RESTRICT restrict
#define EXTERN_PREFIX ""
#define EXTERN_ASM
#define BUILDSUF ""
#define SLIBSUF ""
#define HAVE_MMX2 HAVE_MMXEXT
#define SWS_MAX_FILTER_SIZE 256
#define ARCH_AARCH64 0
#define ARCH_ALPHA 0
#define ARCH_ARM 0
#define ARCH_LOONGARCH 0
#define ARCH_LOONGARCH32 0
#define ARCH_LOONGARCH64 0
#define ARCH_MIPS 0
#define ARCH_MIPS64 0
#define ARCH_PPC 0
#define ARCH_PPC64 0
#define ARCH_RISCV 0
#define ARCH_WASM 0
#define ARCH_X86 0
#define ARCH_X86_32 0
#define ARCH_X86_64 0
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define HAVE_BIGENDIAN 1
#else
#define HAVE_BIGENDIAN 0
#endif
#define HAVE_FAST_UNALIGNED 0
#define HAVE_FAST_64BIT 0
#define HAVE_FAST_CLZ 0
#define HAVE_FAST_CMOV 0
#define HAVE_INLINE_ASM 0
#define HAVE_X86ASM 0
#define HAVE_MMX 0
#define HAVE_MMXEXT 0
#define HAVE_SSE 0
#define HAVE_NEON 0
#define HAVE_ARMV6 0
#define HAVE_THREADS 0
#define HAVE_PTHREADS 0
#define HAVE_W32THREADS 0
#define HAVE_OS2THREADS 0
#define HAVE_ATOMICS_NATIVE 1
#define HAVE_POSIX_MEMALIGN 1
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_MALLOC 0
#define HAVE_SIMD_ALIGN_16 1
#define HAVE_SIMD_ALIGN_32 0
#define HAVE_SIMD_ALIGN_64 0
#define HAVE_ISATTY 0
#define HAVE_LIBC_MSVCRT 0
#define HAVE_CBRT 1
#define HAVE_CBRTF 1
#define HAVE_LLRINT 1
#define HAVE_LLRINTF 1
#define HAVE_EXP2 1
#define HAVE_EXP2F 1
#define HAVE_LOG2 1
#define HAVE_LOG2F 1
#define HAVE_LRINT 1
#define HAVE_LRINTF 1
#define HAVE_ROUND 1
#define HAVE_ROUNDF 1
#define HAVE_TRUNC 1
#define HAVE_TRUNCF 1
#define HAVE_COPYSIGN 1
#define HAVE_ERF 1
#define HAVE_HYPOT 1
#define HAVE_ISINF 1
#define HAVE_ISNAN 1
#define HAVE_ISFINITE 1
#define HAVE_ATANF 1
#define HAVE_ATAN2F 1
#define HAVE_COSF 1
#define HAVE_EXPF 1
#define HAVE_LDEXPF 1
#define HAVE_LOG10F 1
#define HAVE_POWF 1
#define HAVE_SINF 1
#define HAVE_RINT 1
#define CONFIG_SMALL 0
#define CONFIG_HARDCODED_TABLES 0
#define CONFIG_MEMORY_POISONING 0
#define CONFIG_FTRAPV 0
#define CONFIG_GPL 0
#define CONFIG_NONFREE 0
#define CONFIG_VERSION3 0
#define CONFIG_SHARED 0
#define CONFIG_STATIC 1
#define CONFIG_XMA2_DECODER 1
#define CONFIG_XMA1_DECODER 0
#define CONFIG_WMAPRO_DECODER 0
#endif
