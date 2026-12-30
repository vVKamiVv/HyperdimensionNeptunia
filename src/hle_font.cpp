/*
 * Hyperdimension Neptunia (BLUS30701) -- cellFont and cellFontFT handlers.
 *
 * These entry points complete the SDK's font libraries, which hold the font
 * slots and the FreeType library state. Some replace an SDK handler whose
 * parameters differ from the guest ABI; each states the difference.
 */
#include "hle_common.h"

#include "font/cellFont.h"
#include "font/cellFontFT.h"

#include <mutex>
#include <unordered_map>

using namespace nep;

namespace {

/* The only library handle that cellFontFTInit hands out. */
constexpr uint32_t kFreeTypeLibrary = 1;

/* Guest layout of CellFontRenderSurface. The first five fields match the
 * offsets that cellFont.c reads; the scissor rectangle follows them. */
enum : uint32_t {
    SURF_BUFFER     = 0x00,
    SURF_WIDTH_BYTE = 0x04,
    SURF_PIXEL_SIZE = 0x08,
    SURF_WIDTH      = 0x0C,
    SURF_HEIGHT     = 0x10,
    SURF_SCISSOR_X0 = 0x14,
    SURF_SCISSOR_Y0 = 0x18,
    SURF_SCISSOR_X1 = 0x1C,
    SURF_SCISSOR_Y1 = 0x20
};

/* Guest layout of CellFontImageTransInfo, as the title reads it: a glyph image
 * and the place on the surface where the caller blends it. */
enum : uint32_t {
    TRANS_IMAGE              = 0x00,
    TRANS_IMAGE_WIDTH_BYTE   = 0x04,
    TRANS_IMAGE_WIDTH        = 0x08,
    TRANS_IMAGE_HEIGHT       = 0x0C,
    TRANS_SURFACE            = 0x10,
    TRANS_SURFACE_WIDTH_BYTE = 0x14
};

/* Render slant per CellFont address. The SDK keeps the slant in a private slot
 * and has no getter. A font without an entry has a slant of zero. */
std::mutex g_slant_lock;
std::unordered_map<uint32_t, float> g_slants;

/* A float argument; the first is in f1. */
float fpr32(const ppu_context* ctx, unsigned reg)
{
    return static_cast<float>(ctx->fpr[reg]);
}

void store_slant(uint32_t font_ea, float slant)
{
    std::lock_guard<std::mutex> hold(g_slant_lock);
    if (slant == 0.0f)
        g_slants.erase(font_ea);
    else
        g_slants[font_ea] = slant;
}

float load_slant(uint32_t font_ea)
{
    std::lock_guard<std::mutex> hold(g_slant_lock);
    const auto it = g_slants.find(font_ea);
    return it == g_slants.end() ? 0.0f : it->second;
}

/* cellFontInitLibraryFreeTypeWithRevision(u64 revisionFlags,
 *     const CellFontLibraryConfigFT* config, const CellFontLibrary** lib) */
void init_library_freetype_with_revision(ppu_context* ctx)
{
    const uint32_t config_ea = gpr32(ctx, 4);
    const uint32_t lib_ea = gpr32(ctx, 5);

    const uint32_t rc = static_cast<uint32_t>(cellFontFTInit(
        guest_ptr_arg<const CellFontFTConfig>(config_ea), nullptr));
    if (rc != CELL_OK && rc != CELL_FONTFT_ERROR_ALREADY_INITIALIZED) {
        set_result(ctx, rc);
        return;
    }
    if (lib_ea) vm_write32(lib_ea, kFreeTypeLibrary);
    set_result(ctx, CELL_OK);
}

/* cellFontEndLibrary(const CellFontLibrary* lib) */
void end_library(ppu_context* ctx)
{
    /* The only possible failure is an uninitialized library, which is harmless. */
    cellFontFTEnd(gpr32(ctx, 3));
    set_result(ctx, CELL_OK);
}

/* cellFontOpenFontsetOnMemory(const CellFontLibrary* lib,
 *     CellFontType* fontType, CellFont* font) */
void open_fontset_on_memory(ppu_context* ctx)
{
    const uint32_t font_ea = gpr32(ctx, 5);
    const uint32_t rc = static_cast<uint32_t>(cellFontOpenFontset(
        gpr32(ctx, 3), guest_ptr_arg<CellFontType>(gpr32(ctx, 4)),
        guest_ptr_arg<CellFont>(font_ea)));
    if (rc == CELL_OK) store_slant(font_ea, 0.0f);
    set_result(ctx, rc);
}

/* cellFontRenderSurfaceInit(CellFontRenderSurface* surface, void* buffer,
 *     s32 bufWidthByte, s32 pixelSizeByte, s32 w, s32 h) */
void render_surface_init(ppu_context* ctx)
{
    const uint32_t surface = gpr32(ctx, 3);
    const uint32_t width = gpr32(ctx, 7);
    const uint32_t height = gpr32(ctx, 8);

    if (!surface) {
        set_result(ctx, CELL_FONT_ERROR_INVALID_PARAMETER);
        return;
    }
    vm_write32(surface + SURF_BUFFER,     gpr32(ctx, 4));
    vm_write32(surface + SURF_WIDTH_BYTE, gpr32(ctx, 5));
    vm_write32(surface + SURF_PIXEL_SIZE, gpr32(ctx, 6));
    vm_write32(surface + SURF_WIDTH,      width);
    vm_write32(surface + SURF_HEIGHT,     height);
    vm_write32(surface + SURF_SCISSOR_X0, 0);
    vm_write32(surface + SURF_SCISSOR_Y0, 0);
    vm_write32(surface + SURF_SCISSOR_X1, width);
    vm_write32(surface + SURF_SCISSOR_Y1, height);
    set_result(ctx, CELL_OK);
}

/* cellFontSetupRenderEffectSlant(CellFont* font, float slant) */
void setup_render_effect_slant(ppu_context* ctx)
{
    const uint32_t font_ea = gpr32(ctx, 3);
    const float slant = fpr32(ctx, 1);

    const uint32_t rc = static_cast<uint32_t>(
        cellFontSetEffectSlant(guest_ptr_arg<CellFont>(font_ea), slant));
    if (rc == CELL_OK) store_slant(font_ea, slant);
    set_result(ctx, rc);
}

/* cellFontGetRenderEffectSlant(CellFont* font, float* slant) */
void get_render_effect_slant(ppu_context* ctx)
{
    const uint32_t slant_ea = gpr32(ctx, 4);
    if (slant_ea) write_f32(slant_ea, load_slant(gpr32(ctx, 3)));
    set_result(ctx, CELL_OK);
}

/* cellFontGetKerning(CellFont* font, u32 preCode, u32 code,
 *     CellFontKerning* kerning) */
void get_kerning(ppu_context* ctx)
{
    /* The font backend has no kerning pairs, so both offsets are zero. */
    const uint32_t kerning = gpr32(ctx, 6);
    if (kerning) {
        write_f32(kerning + 0, 0.0f);   /* offsetX */
        write_f32(kerning + 4, 0.0f);   /* offsetY */
    }
    set_result(ctx, CELL_OK);
}

/* cellFontGetFontIdCode(CellFont* font, u32 code, u32* fontId, u32* fontCode)
 *
 * A fontset can combine several faces. The title calls this for each character
 * and compares fontId with the previous one to detect a change of face. Each
 * SDK font has one face, so the id is constant and the code is unchanged. */
void get_font_id_code(ppu_context* ctx)
{
    const uint32_t font_ea = gpr32(ctx, 3);
    const uint32_t code = gpr32(ctx, 4);
    const uint32_t font_id_ea = gpr32(ctx, 5);
    const uint32_t font_code_ea = gpr32(ctx, 6);

    if (!font_ea) {
        set_result(ctx, CELL_FONT_ERROR_INVALID_PARAMETER);
        return;
    }
    if (font_id_ea) vm_write32(font_id_ea, 0);
    if (font_code_ea) vm_write32(font_code_ea, code);
    set_result(ctx, CELL_OK);
}

/* ---------------------------------------------------------------------------
 * Overrides
 *
 * The SDK's generic adapter forwards r3..r10 as integers and never reads the
 * floating-point registers. A float argument still occupies its general-purpose
 * slot, so the arguments after it keep their position in the register order.
 * ------------------------------------------------------------------------- */

/* cellFontCreateRenderer(const CellFontLibrary* lib,
 *     const CellFontRendererConfig* config, CellFontRenderer* renderer)
 *
 * The SDK has no config parameter and stores the renderer index over it. */
void create_renderer(ppu_context* ctx)
{
    set_result(ctx, static_cast<uint32_t>(cellFontCreateRenderer(
        gpr32(ctx, 3), guest_ptr_arg<CellFontRenderer>(gpr32(ctx, 5)))));
}

/* cellFontDestroyRenderer(CellFontRenderer* renderer)
 *
 * The SDK takes the index by value and rejects the address passed here. */
void destroy_renderer(ppu_context* ctx)
{
    const uint32_t renderer = gpr32(ctx, 3);
    set_result(ctx, renderer
        ? static_cast<uint32_t>(cellFontDestroyRenderer(vm_read32(renderer)))
        : CELL_FONT_ERROR_INVALID_PARAMETER);
}

/* cellFontBindRenderer(CellFont* font, CellFontRenderer* renderer)
 *
 * The SDK takes the index by value and rejects the address passed here. */
void bind_renderer(ppu_context* ctx)
{
    const uint32_t renderer = gpr32(ctx, 4);
    set_result(ctx, renderer
        ? static_cast<uint32_t>(cellFontBindRenderer(
              guest_ptr_arg<CellFont>(gpr32(ctx, 3)), vm_read32(renderer)))
        : CELL_FONT_ERROR_INVALID_PARAMETER);
}

/* cellFontOpenFontMemory(const CellFontLibrary* lib, void* fontAddr,
 *     u32 fontSize, u32 subNum, s32 uniqueId, CellFont* font)
 *
 * The SDK expects the font first and has no library parameter, so it would
 * write the font to the address held in the library handle. */
void open_font_memory(ppu_context* ctx)
{
    const uint32_t font_ea = gpr32(ctx, 8);
    const uint32_t rc = static_cast<uint32_t>(cellFontOpenFontMemory(
        guest_ptr_arg<CellFont>(font_ea), guest_ptr_arg<const void>(gpr32(ctx, 4)),
        gpr32(ctx, 5), gpr32(ctx, 6), static_cast<s32>(gpr32(ctx, 7))));
    if (rc == CELL_OK) store_slant(font_ea, 0.0f);
    set_result(ctx, rc);
}

/* cellFontSetScalePixel and cellFontSetupRenderScalePixel(CellFont* font,
 *     float w, float h)
 *
 * The scale is in f1 and f2. A zero selects the same scale as the other axis;
 * the title always passes a zero width, which the SDK would take literally and
 * report zero-width glyphs. */
template <s32 (*SetScale)(CellFont*, float, float)>
void set_scale_pixel(ppu_context* ctx)
{
    const float w = fpr32(ctx, 1);
    const float h = fpr32(ctx, 2);
    set_result(ctx, static_cast<uint32_t>(SetScale(
        guest_ptr_arg<CellFont>(gpr32(ctx, 3)), w == 0.0f ? h : w, h == 0.0f ? w : h)));
}

/* cellFontRenderCharGlyphImage(CellFont* font, u32 code,
 *     CellFontRenderSurface* surface, float x, float y,
 *     CellFontGlyphMetrics* metrics, CellFontImageTransInfo* transInfo)
 *
 * The position is in f1 and f2, which leaves r6 and r7 unused; metrics is in r8
 * and transInfo in r9. Two conventions differ from the SDK as well:
 *
 *  - y is the top of the text line. The SDK expects the baseline.
 *  - On hardware the caller blends the glyph image onto the surface. The SDK
 *    draws onto the surface itself and would fill r9 with its own, different
 *    CellFontGlyphImage. The SDK gets no image, and the title gets an empty one
 *    so that it has nothing left to blend. */
void render_char_glyph_image(ppu_context* ctx)
{
    CellFont* const font = guest_ptr_arg<CellFont>(gpr32(ctx, 3));
    const uint32_t surface = gpr32(ctx, 5);
    const uint32_t trans = gpr32(ctx, 9);

    /* The guest stack below r1 is free for the callee and holds the layout. */
    const uint32_t layout = (gpr32(ctx, 1) - 0x40u) & ~0xFu;
    uint32_t rc = static_cast<uint32_t>(cellFontGetHorizontalLayout(
        font, guest_ptr_arg<CellFontHorizontalLayout>(layout)));
    if (rc != CELL_OK) {
        set_result(ctx, rc);
        return;
    }
    const float base_line_y = std::bit_cast<float>(vm_read32(layout));

    rc = static_cast<uint32_t>(cellFontRenderCharGlyphImage(
        font, gpr32(ctx, 4), guest_ptr_arg<CellFontRenderSurface>(surface),
        fpr32(ctx, 1), fpr32(ctx, 2) + base_line_y,
        guest_ptr_arg<CellFontGlyphMetrics>(gpr32(ctx, 8)), nullptr));
    if (rc == CELL_OK && trans) {
        vm_write32(trans + TRANS_IMAGE,              0);
        vm_write32(trans + TRANS_IMAGE_WIDTH_BYTE,   0);
        vm_write32(trans + TRANS_IMAGE_WIDTH,        0);
        vm_write32(trans + TRANS_IMAGE_HEIGHT,       0);
        vm_write32(trans + TRANS_SURFACE,
                   surface ? vm_read32(surface + SURF_BUFFER) : 0);
        vm_write32(trans + TRANS_SURFACE_WIDTH_BYTE,
                   surface ? vm_read32(surface + SURF_WIDTH_BYTE) : 0);
    }
    set_result(ctx, rc);
}

}  // namespace

void nep::register_font_hle()
{
    override_hle(0x042E74E3u, "cellFontCreateRenderer", create_renderer);
    override_hle(0x21EBB248u, "cellFontDestroyRenderer", destroy_renderer);
    override_hle(0x66A23100u, "cellFontBindRenderer", bind_renderer);
    override_hle(0x9E19072Bu, "cellFontOpenFontMemory", open_font_memory);
    override_hle(0x297F0E93u, "cellFontSetScalePixel",
                 set_scale_pixel<cellFontSetScalePixel>);
    override_hle(0x227E1E3Cu, "cellFontSetupRenderScalePixel",
                 set_scale_pixel<cellFontSetupRenderScalePixel>);
    override_hle(0x88BE4799u, "cellFontRenderCharGlyphImage", render_char_glyph_image);

    register_if_missing(0x7A0A83C4u, "cellFontInitLibraryFreeTypeWithRevision",
                        init_library_freetype_with_revision);
    register_if_missing(0x40D40544u, "cellFontEndLibrary", end_library);
    register_if_missing(0x073FA321u, "cellFontOpenFontsetOnMemory", open_fontset_on_memory);
    register_if_missing(0x90B9465Eu, "cellFontRenderSurfaceInit", render_surface_init);
    register_if_missing(0x78D05E08u, "cellFontSetupRenderEffectSlant", setup_render_effect_slant);
    register_if_missing(0xCED4DDA9u, "cellFontGetRenderEffectSlant", get_render_effect_slant);
    register_if_missing(0x06BE743Du, "cellFontGetKerning", get_kerning);
    register_if_missing(0x98AC5524u, "cellFontGetFontIdCode", get_font_id_code);
}
