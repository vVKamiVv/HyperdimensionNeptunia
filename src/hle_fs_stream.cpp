/*
 * Hyperdimension Neptunia (BLUS30701) -- cellFs streaming reads (cellFsSt*).
 *
 * On hardware a streaming read prefetches into a ring buffer. Host reads are
 * fast enough to be served on demand, so the ring buffer settings are unused
 * and each call is forwarded to the SDK's cellFsLseek or cellFsRead.
 */
#include "hle_common.h"

#include <algorithm>
#include <mutex>
#include <stdio.h>
#include <unordered_map>

extern "C" {
void ps3_hle_call(uint32_t nid, ppu_context* ctx);

/* Returns the host stream of an open cellFs descriptor, or null (ppu_fs.cpp). */
FILE* ppu_cellfs_file_for_fd(int fd);
}

using namespace nep;

namespace {

constexpr uint32_t kNidCellFsRead  = 0x4D5FF8E2u;
constexpr uint32_t kNidCellFsLseek = 0xA397D042u;
constexpr uint64_t kSeekSet = 0;   /* CELL_FS_SEEK_SET */

struct Stream {
    bool     active = false;    /* between ReadStart and ReadStop */
    bool     bounded = false;   /* false: read until the end of the file */
    uint64_t remaining = 0;     /* bytes left when bounded */
};

/* Streams by descriptor, from ReadInit to ReadFinish. The lock is never held
 * across ps3_hle_call, which can run guest callbacks. */
std::mutex g_stream_lock;
std::unordered_map<int32_t, Stream> g_streams;

int32_t fd_arg(const ppu_context* ctx)
{
    return static_cast<int32_t>(gpr32(ctx, 3));
}

/* cellFsStReadInit(s32 fd, const CellFsRingBuffer* ringbuf) */
void st_read_init(ppu_context* ctx)
{
    const int32_t fd = fd_arg(ctx);
    if (!ppu_cellfs_file_for_fd(fd)) {
        set_result(ctx, CELL_EBADF);
        return;
    }
    {
        /* A closed descriptor can be reused, so any old state is replaced. */
        std::lock_guard<std::mutex> hold(g_stream_lock);
        g_streams[fd] = Stream{};
    }
    set_result(ctx, CELL_OK);
}

/* cellFsStReadStart(s32 fd, u64 offset, u64 size) */
void st_read_start(ppu_context* ctx)
{
    const int32_t fd = fd_arg(ctx);
    const uint64_t offset = ctx->gpr[4];
    const uint64_t size = ctx->gpr[5];
    {
        std::lock_guard<std::mutex> hold(g_stream_lock);
        if (!g_streams.contains(fd)) {
            set_result(ctx, CELL_ENXIO);
            return;
        }
    }

    /* cellFsLseek(fd, offset, whence, pos): the new position is not needed. */
    set_result(ctx, static_cast<uint32_t>(fd));
    ctx->gpr[4] = offset;
    ctx->gpr[5] = kSeekSet;
    ctx->gpr[6] = 0;
    ps3_hle_call(kNidCellFsLseek, ctx);
    if (gpr32(ctx, 3) != CELL_OK) return;

    std::lock_guard<std::mutex> hold(g_stream_lock);
    g_streams[fd] = Stream{true, size != 0, size};
}

/* cellFsStRead(s32 fd, char* buf, u64 size, u64* rsize) */
void st_read(ppu_context* ctx)
{
    const int32_t fd = fd_arg(ctx);
    const uint32_t rsize_ea = gpr32(ctx, 6);
    uint64_t size = ctx->gpr[5];

    if (!rsize_ea) {
        set_result(ctx, CELL_EFAULT);
        return;
    }
    vm_write64(rsize_ea, 0);
    {
        std::lock_guard<std::mutex> hold(g_stream_lock);
        const auto it = g_streams.find(fd);
        if (it == g_streams.end() || !it->second.active) {
            set_result(ctx, CELL_ENXIO);
            return;
        }
        if (it->second.bounded) size = std::min(size, it->second.remaining);
    }
    if (size == 0) {
        /* The end of the range reads as zero bytes, like the end of a file. */
        set_result(ctx, CELL_OK);
        return;
    }

    /* cellFsRead takes the same arguments; only the size can differ. */
    ctx->gpr[5] = size;
    ps3_hle_call(kNidCellFsRead, ctx);
    if (gpr32(ctx, 3) != CELL_OK) return;

    const uint64_t got = vm_read64(rsize_ea);
    std::lock_guard<std::mutex> hold(g_stream_lock);
    const auto it = g_streams.find(fd);
    if (it != g_streams.end() && it->second.bounded)
        it->second.remaining -= std::min(got, it->second.remaining);
}

/* cellFsStReadStop(s32 fd): the stream can be started again afterwards. */
void st_read_stop(ppu_context* ctx)
{
    {
        std::lock_guard<std::mutex> hold(g_stream_lock);
        const auto it = g_streams.find(fd_arg(ctx));
        if (it != g_streams.end()) it->second.active = false;
    }
    set_result(ctx, CELL_OK);
}

/* cellFsStReadFinish(s32 fd) */
void st_read_finish(ppu_context* ctx)
{
    {
        std::lock_guard<std::mutex> hold(g_stream_lock);
        g_streams.erase(fd_arg(ctx));
    }
    set_result(ctx, CELL_OK);
}

}  // namespace

void nep::register_fs_stream_hle()
{
    register_if_missing(0x2664C8AEu, "cellFsStReadInit", st_read_init);
    register_if_missing(0x8DF28FF9u, "cellFsStReadStart", st_read_start);
    register_if_missing(0x27800C6Bu, "cellFsStRead", st_read);
    register_if_missing(0xF8E5D9A0u, "cellFsStReadStop", st_read_stop);
    register_if_missing(0xD73938DFu, "cellFsStReadFinish", st_read_finish);
}
