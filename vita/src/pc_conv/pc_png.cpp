#include "pc_png.h"
#include <string.h>

namespace pcconv {

static void Be32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

PngOut::~PngOut() {
    if (open_z_) deflateEnd(&z_);
    if (f_) fclose(f_);
}

bool PngOut::Put(const void* p, size_t n) {
    if (!ok_) return false;
    if (n && fwrite(p, 1, n, f_) != n) ok_ = false;
    return ok_;
}

bool PngOut::Open(const std::string& path, int w, int h, int color_type, int level) {
    w_ = w; h_ = h; rows_ = 0;
    bpp_ = color_type == 6 ? 4 : 1;
    f_ = fopen(path.c_str(), "wb");
    if (!f_) return false;
    ok_ = true;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    Put(sig, 8);
    uint8_t ih[8 + 13 + 4];
    Be32(ih, 13);
    memcpy(ih + 4, "IHDR", 4);
    Be32(ih + 8, (uint32_t)w);
    Be32(ih + 12, (uint32_t)h);
    ih[16] = 8; ih[17] = (uint8_t)color_type; ih[18] = 0; ih[19] = 0; ih[20] = 0;
    Be32(ih + 21, (uint32_t)crc32(crc32(0, NULL, 0), ih + 4, 17));
    Put(ih, sizeof ih);
    idat_pos_ = ftell(f_);
    uint8_t hd[8] = {0, 0, 0, 0, 'I', 'D', 'A', 'T'};  // length patched in Close()
    Put(hd, 8);
    crc_ = (uint32_t)crc32(crc32(0, NULL, 0), hd + 4, 4);
    memset(&z_, 0, sizeof z_);
    if (deflateInit(&z_, level) != Z_OK) { ok_ = false; return false; }  // defaults: windowBits 15, memLevel 8
    open_z_ = true;
    out_.resize(64 * 1024);
    return ok_;
}

bool PngOut::Feed(const uint8_t* p, size_t n, int flush) {
    z_.next_in = (Bytef*)p;
    z_.avail_in = (uInt)n;
    for (;;) {
        z_.next_out = &out_[0];
        z_.avail_out = (uInt)out_.size();
        int rc = deflate(&z_, flush);
        if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) { ok_ = false; return false; }
        size_t got = out_.size() - z_.avail_out;
        if (got) {
            crc_ = (uint32_t)crc32(crc_, &out_[0], (uInt)got);
            idat_len_ += (uint32_t)got;
            Put(&out_[0], got);
        }
        if (rc == Z_STREAM_END) break;
        if (z_.avail_out != 0 && z_.avail_in == 0) break;
    }
    return ok_;
}

bool PngOut::Row(const uint8_t* px) {
    if (!ok_) return false;
    size_t n = (size_t)w_ * bpp_;
    static const uint8_t zero = 0;
    if (!Feed(&zero, 1, Z_NO_FLUSH)) return false;
    if (!Feed(px, n, Z_NO_FLUSH)) return false;
    rows_++;
    return true;
}

bool PngOut::Close() {
    if (!f_) return false;
    if (ok_ && rows_ == h_) Feed(NULL, 0, Z_FINISH); else ok_ = false;
    uint8_t t[4];
    Be32(t, crc_);
    Put(t, 4);
    static const uint8_t iend[12] = {0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82};
    Put(iend, 12);
    if (ok_) {
        long end = ftell(f_);
        uint8_t l[4];
        Be32(l, idat_len_);
        if (fseek(f_, idat_pos_, SEEK_SET) != 0 || fwrite(l, 1, 4, f_) != 4) ok_ = false;
        bytes_ = (uint64_t)end;
    }
    if (open_z_) { deflateEnd(&z_); open_z_ = false; }
    if (fclose(f_) != 0) ok_ = false;
    f_ = NULL;
    return ok_;
}

}  // namespace pcconv
