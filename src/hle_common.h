/*
 * Hyperdimension Neptunia (BLUS30701) -- helpers shared by the HLE handlers.
 *
 * A handler receives the full PPU context. Integer and pointer arguments are in
 * r3..r10, floating-point arguments are in f1..f13, and the result goes in r3.
 * Guest memory is big-endian; vm_read* and vm_write* swap as needed.
 */
#ifndef NEP_HLE_COMMON_H
#define NEP_HLE_COMMON_H

#include "ppu_recomp.h"          /* ppu_context, vm_read*, vm_write* */
#include "ps3emu/error_codes.h"  /* CELL_OK and the generic error codes */

#include <atomic>
#include <bit>
#include <stdint.h>

namespace nep {

/* Registers a handler unless the SDK already provides one for the NID. */
void register_if_missing(uint32_t nid, const char* name, void (*fn)(ppu_context*));

/* Registers a handler in place of the SDK's generic one, for functions whose
 * guest ABI the SDK does not follow. ps3_hle_call searches context handlers
 * before the generic NID table. The first context handler for a NID wins, so
 * this cannot replace one that the SDK registered as a context handler. */
void override_hle(uint32_t nid, const char* name, void (*fn)(ppu_context*));

/* One registration function per handler file. */
void register_font_hle();
void register_fs_stream_hle();
void register_l10n_hle();

/* The low word of a general-purpose register: a guest address or 32-bit value. */
inline uint32_t gpr32(const ppu_context* ctx, unsigned reg)
{
    return static_cast<uint32_t>(ctx->gpr[reg]);
}

/* Stores a 32-bit result in r3, sign-extended as the PPC64 ABI requires. */
inline void set_result(ppu_context* ctx, uint32_t code)
{
    ctx->gpr[3] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(code)));
}

/* SDK library functions take guest addresses in pointer-typed parameters. */
template <typename T>
inline T* guest_ptr_arg(uint32_t ea)
{
    return reinterpret_cast<T*>(static_cast<uintptr_t>(ea));
}

inline void write_f32(uint32_t ea, float value)
{
    vm_write32(ea, std::bit_cast<uint32_t>(value));
}

/* True for the first caller only; it guards a message that is logged once. */
inline bool first_time(std::atomic_flag& flag)
{
    return !flag.test_and_set(std::memory_order_relaxed);
}

}  // namespace nep

#endif /* NEP_HLE_COMMON_H */
