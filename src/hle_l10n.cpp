/*
 * Hyperdimension Neptunia (BLUS30701) -- cellL10n string conversions.
 *
 * Every function here has the same signature:
 *
 *   L10nResult XstoYs(const void* src, size_t* src_len, void* dst, size_t* dst_len)
 *
 * Both lengths are big-endian 32-bit values. They count bytes for every
 * encoding, UCS-2 included: the title passes 0x102 and 0x402 for two adjacent
 * UCS-2 buffers of exactly those byte sizes.
 *
 * Conversion stops at a terminator or after *src_len bytes. On return *src_len
 * holds the bytes consumed and *dst_len the bytes produced, without the
 * terminator, which is appended when it fits. A failed conversion keeps the
 * characters converted before the failure. A null dst only measures.
 */
#include "hle_common.h"

#include <algorithm>
#include <stddef.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace nep;

namespace {

/* L10nResult. The library returns these small values, not CELL error codes. */
enum L10nResult : uint32_t {
    ConversionOK     = 0,
    SRCIllegal       = 1,   /* malformed input, or no equivalent in the target */
    DSTExhausted     = 2,
    ConverterUnknown = 3
};

enum class Encoding { Utf8, Ucs2, ShiftJis, EucKr };

/* The longest character in any supported encoding, in bytes. */
constexpr size_t kMaxCharBytes = 4;

/* One decoded character; a length of zero marks a malformed sequence. */
struct Decoded {
    char32_t code = 0;
    size_t   length = 0;
};

bool is_surrogate(char32_t code)
{
    return code >= 0xD800 && code <= 0xDFFF;
}

Decoded decode_utf8(const uint8_t* s, size_t avail)
{
    static constexpr char32_t kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};
    const uint8_t lead = s[0];
    if (lead < 0x80) return {lead, 1};

    const size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    if (lead < 0xC2 || lead > 0xF4 || length > avail) return {};
    char32_t code = lead & (0x7Fu >> length);
    for (size_t i = 1; i < length; i++) {
        if ((s[i] & 0xC0) != 0x80) return {};
        code = (code << 6) | (s[i] & 0x3Fu);
    }
    if (code < kSmallest[length] || code > 0x10FFFF || is_surrogate(code)) return {};
    return {code, length};
}

size_t encode_utf8(char32_t code, uint8_t* out)
{
    if (code < 0x80) {
        out[0] = static_cast<uint8_t>(code);
        return 1;
    }
    const size_t length = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (size_t i = length - 1; i > 0; i--) {
        out[i] = static_cast<uint8_t>(0x80 | (code & 0x3F));
        code >>= 6;
    }
    out[0] = static_cast<uint8_t>((0xF00u >> length) | code);
    return length;
}

#ifdef _WIN32

/* Windows code page 932 is Shift-JIS and 949 is a superset of EUC-KR. */
UINT code_page(Encoding encoding)
{
    return encoding == Encoding::ShiftJis ? 932 : 949;
}

Decoded decode_multibyte(Encoding encoding, const uint8_t* s, size_t avail)
{
    if (s[0] < 0x80) return {s[0], 1};

    const UINT page = code_page(encoding);
    const size_t length = IsDBCSLeadByteEx(page, s[0]) ? 2 : 1;
    if (length > avail) return {};
    wchar_t wide[2];
    const int count = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS,
                                          reinterpret_cast<const char*>(s),
                                          static_cast<int>(length), wide, 2);
    if (count != 1) return {};
    return {static_cast<char32_t>(wide[0]), length};
}

size_t encode_multibyte(Encoding encoding, char32_t code, uint8_t* out)
{
    if (code < 0x80) {
        out[0] = static_cast<uint8_t>(code);
        return 1;
    }
    if (code > 0xFFFF) return 0;   /* both code pages lie within the BMP */

    const wchar_t wide = static_cast<wchar_t>(code);
    BOOL replaced = FALSE;
    const int count = WideCharToMultiByte(code_page(encoding), WC_NO_BEST_FIT_CHARS,
                                          &wide, 1, reinterpret_cast<char*>(out),
                                          static_cast<int>(kMaxCharBytes), nullptr, &replaced);
    return count > 0 && !replaced ? static_cast<size_t>(count) : 0;
}

#else

/* Without a system code page table only the ASCII range converts. */
Decoded decode_multibyte(Encoding, const uint8_t* s, size_t)
{
    return s[0] < 0x80 ? Decoded{s[0], 1} : Decoded{};
}

size_t encode_multibyte(Encoding, char32_t code, uint8_t* out)
{
    if (code >= 0x80) return 0;
    out[0] = static_cast<uint8_t>(code);
    return 1;
}

#endif

Decoded decode(Encoding encoding, const uint8_t* s, size_t avail)
{
    if (encoding == Encoding::Utf8) return decode_utf8(s, avail);
    if (encoding != Encoding::Ucs2) return decode_multibyte(encoding, s, avail);

    if (avail < 2) return {};
    const char32_t code = (static_cast<char32_t>(s[0]) << 8) | s[1];
    return is_surrogate(code) ? Decoded{} : Decoded{code, 2};
}

/* Returns the number of bytes written, or zero without an equivalent. */
size_t encode(Encoding encoding, char32_t code, uint8_t* out)
{
    if (encoding == Encoding::Utf8) return encode_utf8(code, out);
    if (encoding != Encoding::Ucs2) return encode_multibyte(encoding, code, out);

    if (code > 0xFFFF) return 0;
    out[0] = static_cast<uint8_t>(code >> 8);
    out[1] = static_cast<uint8_t>(code);
    return 2;
}

L10nResult convert(Encoding from, Encoding to, const ppu_context* ctx)
{
    const uint32_t src = gpr32(ctx, 3);
    const uint32_t src_len_ea = gpr32(ctx, 4);
    const uint32_t dst = gpr32(ctx, 5);
    const uint32_t dst_len_ea = gpr32(ctx, 6);
    if (!src || !src_len_ea) return SRCIllegal;
    if (!dst_len_ea) return DSTExhausted;

    const uint32_t src_len = vm_read32(src_len_ea);
    const uint32_t capacity = dst ? vm_read32(dst_len_ea) : UINT32_MAX;
    uint32_t consumed = 0;
    uint32_t produced = 0;
    L10nResult result = ConversionOK;

    while (consumed < src_len) {
        uint8_t in[kMaxCharBytes];
        const size_t avail = std::min<size_t>(kMaxCharBytes, src_len - consumed);
        for (size_t i = 0; i < avail; i++)
            in[i] = vm_read8(src + consumed + static_cast<uint32_t>(i));

        const Decoded next = decode(from, in, avail);
        if (next.length == 0) {
            result = SRCIllegal;
            break;
        }
        if (next.code == 0) break;   /* the terminator */

        uint8_t out[kMaxCharBytes];
        const size_t length = encode(to, next.code, out);
        if (length == 0) {
            result = SRCIllegal;
            break;
        }
        if (length > capacity - produced) {
            result = DSTExhausted;
            break;
        }
        if (dst) {
            for (size_t i = 0; i < length; i++)
                vm_write8(dst + produced + static_cast<uint32_t>(i), out[i]);
        }
        consumed += static_cast<uint32_t>(next.length);
        produced += static_cast<uint32_t>(length);
    }

    const uint32_t terminator = to == Encoding::Ucs2 ? 2 : 1;
    if (dst && capacity - produced >= terminator) {
        for (uint32_t i = 0; i < terminator; i++) vm_write8(dst + produced + i, 0);
    }
    vm_write32(src_len_ea, consumed);
    vm_write32(dst_len_ea, produced);
    return result;
}

template <Encoding From, Encoding To>
void convert_string(ppu_context* ctx)
{
    set_result(ctx, convert(From, To, ctx));
}

}  // namespace

void nep::register_l10n_hle()
{
    using enum Encoding;
    register_if_missing(0x33435818u, "SJISstoUTF8s", convert_string<ShiftJis, Utf8>);
    register_if_missing(0xDD5EBDEBu, "UTF8stoSJISs", convert_string<Utf8, ShiftJis>);
    register_if_missing(0xF9B1896Du, "SJISstoUCS2s", convert_string<ShiftJis, Ucs2>);
    register_if_missing(0x0D90A48Du, "UCS2stoSJISs", convert_string<Ucs2, ShiftJis>);
    register_if_missing(0x2B84030Cu, "EUCKRstoUTF8s", convert_string<EucKr, Utf8>);
    register_if_missing(0x14F504B8u, "EUCKRstoUCS2s", convert_string<EucKr, Ucs2>);
    register_if_missing(0xDC54886Cu, "UCS2stoEUCKRs", convert_string<Ucs2, EucKr>);
}
