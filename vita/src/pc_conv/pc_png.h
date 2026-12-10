// Streaming PNG writer (8-bit grey or RGBA, filter 0, one IDAT) for the on-Vita PC converter (card L2j4).
// Rows are deflated as they arrive, so no whole-image buffer is needed. Output equals Python zlib.compress(raw, level)
// wrapped in IHDR/IDAT/IEND (same as convert.py write_png / convert_ui.py write_grey_png).
#ifndef PC_CONV_PC_PNG_H
#define PC_CONV_PC_PNG_H

#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <zlib.h>

namespace pcconv {

// FW: streaming PNG writer (lean memory)
class PngOut {
public:
    PngOut() : f_(NULL), ok_(false), open_z_(false), idat_len_(0), crc_(0), idat_pos_(0), bytes_(0) {}
    ~PngOut();
    // color_type 6 = RGBA (4 bytes/px), 0 = grey (1 byte/px)
    bool Open(const std::string& path, int w, int h, int color_type, int level);
    bool Row(const uint8_t* px);  // exactly w*bpp bytes
    bool Close();                 // finishes the file; false if any write failed
    uint64_t bytes() const { return bytes_; }

private:
    bool Put(const void* p, size_t n);
    bool Feed(const uint8_t* p, size_t n, int flush);
    FILE* f_;
    bool ok_, open_z_;
    z_stream z_;
    uint32_t idat_len_;
    uint32_t crc_;
    long idat_pos_;
    uint64_t bytes_;
    int w_, h_, bpp_, rows_;
    std::vector<uint8_t> out_;
};

}  // namespace pcconv

#endif
