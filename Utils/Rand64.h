#pragma once

/* ================================================================================================
 * Rand64.h -- 无 Win32 API 依赖的 x64 随机数生成器 (SPNetVerify 专用)
 *
 * 默认路径: CPU intrinsic (RDRAND + RDTSC), 编译器直接生成硬件指令, 不调任何 kernel32
 * 备选路径: shellcode 字节码 (RAND_USE_SHELLCODE), 需 VirtualAlloc 执行, 默认关闭
 *
 * 接口:
 *   uint64_t Rand64()                 -- 单次取 64 位随机 (硬件优先, xorshift 兜底)
 *   template<class T> T RandRange(T lo, T hi) -- 取 [lo, hi-1] 均匀分布
 *   template<class T> T spRandom(T lo, T hi) -- 兼容旧接口 (等价 RandRange)
 * ================================================================================================ */

#include <stdint.h>
#include <intrin.h>
#include <immintrin.h>

/* ---------- x64 RDRAND shellcode 字节码 (可选启用, 需 VirtualAlloc RWX + FlushInstructionCache) ---------- */
/* 0: 48 0F C7 F0   rdrand rax   ; 硬件真随机 */
/* 4: 73 FB         jnc -5       ; CF=0 (重试) 就跳回, CF=1 (成功) 继续 */
/* 6: C3            ret          ; 返回值在 rax */
#ifdef RAND_USE_SHELLCODE
static const unsigned char g_rdrand64_sc[] = { 0x48, 0x0f, 0xc7, 0xf0, 0x73, 0xfb, 0xc3 };
#endif

/* ---------- xorshift64* (纯算法, 不调任何指令) ---------- */
static inline uint64_t Rand64_Xs64(uint64_t& state) {
	uint64_t x = state;
	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	state = x;
	return x * 0x2545F4914F6CDD1DULL;
}

/* ---------- 全局 xorshift 种子; 首次用 RDTSC 初始化 ---------- */
static inline uint64_t& Rand64_Seed() {
	static uint64_t s = __rdtsc() ^ (uint64_t)(__rdtscp(0) * 1103515245ULL + 12345ULL);
	return s;
}

/* ---------- 单次 64 位随机: RDRAND 硬件优先, xorshift 兜底 ---------- */
static inline uint64_t Rand64() {
	uint64_t v = 0;
	/* RDRAND intrinsic: 编译器直接生成 0F C7 F0 指令, 不调任何 API */
	for (int i = 0; i < 8; i++) {
		if (_rdrand64_step(&v))
			return v;
	}
	/* RDRAND 不可用 (老 CPU) 或连续失败: 退回 xorshift64* */
	return Rand64_Xs64(Rand64_Seed());
}

/* ---------- 单次 32 位随机 ---------- */
static inline uint32_t Rand32() { return (uint32_t)Rand64(); }

/* ---------- [lo, hi) 均匀分布, 用 rejection sampling 消除低位偏差 ---------- */
template <class T>
inline T RandRange(T lo, T hi) {
	if (hi <= lo) return lo;
	uint64_t range = (uint64_t)(hi - lo);
	uint64_t limit = (~0ULL - range + 1) % range;
	uint64_t r;
	do { r = Rand64(); } while (r < limit);
	return (T)(lo + (r % range));
}

/* ---------- 兼容 SP 自动生成的 spRandom 接口, 签名与原版完全一致 ---------- */
template <class T>
inline T spRandom(IN T u64x, T u64y) {
	return RandRange(u64x, u64y);
}
