#include "xma.h"

#include <cstdio>
#include <cstring>

#ifdef MDD_HAVE_XMA
#include "xma_api.h"  // vita/third_party/xma (FFmpeg 8.0.1 xma2 decoder subset, LGPL-2.1+)
#endif

namespace x360conv {

static uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void le16(std::vector<uint8_t>* o, uint32_t v) { o->push_back((uint8_t)v); o->push_back((uint8_t)(v >> 8)); }
static void le32(std::vector<uint8_t>* o, uint32_t v) { le16(o, v & 0xFFFF); le16(o, v >> 16); }
static void tag(std::vector<uint8_t>* o, const char* t) { o->insert(o->end(), t, t + 4); }

bool ParseXma2Format(const std::vector<uint8_t>& f, Xma2Info* x, std::string* err) {
    if (f.size() < 52) { if (err) *err = "xma2: format too short"; return false; }
    const uint8_t* p = &f[0];
    x->tag = be16(p); x->channels = be16(p + 2); x->rate = be32(p + 4); x->avg_bytes = be32(p + 8);
    x->block_align = be16(p + 12); x->bits = be16(p + 14); x->cb_size = be16(p + 16);
    if (x->tag != 0x166 || x->cb_size != 34) { if (err) *err = "not XMA2"; return false; }
    p += 18;
    x->num_streams = be16(p); x->channel_mask = be32(p + 2); x->samples_encoded = be32(p + 6);
    x->bytes_per_block = be32(p + 10); x->play_begin = be32(p + 14); x->play_length = be32(p + 18);
    x->loop_begin = be32(p + 22); x->loop_length = be32(p + 26); x->loop_count = p[30]; x->encoder_version = p[31];
    x->block_count = be16(p + 32);
    return true;
}

void Xma2Extradata(const Xma2Info& x, uint8_t out[34]) {
    std::vector<uint8_t> o;
    le16(&o, x.num_streams); le32(&o, x.channel_mask); le32(&o, x.samples_encoded); le32(&o, x.bytes_per_block);
    le32(&o, x.play_begin); le32(&o, x.play_length); le32(&o, x.loop_begin); le32(&o, x.loop_length);
    o.push_back(x.loop_count); o.push_back(x.encoder_version); le16(&o, x.block_count);
    memcpy(out, &o[0], 34);
}

bool Xma2Riff(const std::vector<uint8_t>& fmt_be, const std::vector<uint8_t>& data, std::vector<uint8_t>* riff,
              Xma2Info* info, std::string* err) {
    Xma2Info x;
    if (!ParseXma2Format(fmt_be, &x, err)) return false;
    std::vector<uint8_t> fmt;
    le16(&fmt, x.tag); le16(&fmt, x.channels); le32(&fmt, x.rate); le32(&fmt, x.avg_bytes);
    le16(&fmt, x.block_align); le16(&fmt, x.bits); le16(&fmt, x.cb_size);
    uint8_t ext[34];
    Xma2Extradata(x, ext);
    fmt.insert(fmt.end(), ext, ext + 34);
    std::vector<uint8_t> body;
    tag(&body, "WAVE"); tag(&body, "fmt "); le32(&body, (uint32_t)fmt.size());
    body.insert(body.end(), fmt.begin(), fmt.end());
    tag(&body, "data"); le32(&body, (uint32_t)data.size());
    body.insert(body.end(), data.begin(), data.end());
    riff->clear();
    tag(riff, "RIFF"); le32(riff, (uint32_t)body.size());
    riff->insert(riff->end(), body.begin(), body.end());
    if (info) *info = x;
    return true;
}

bool WriteWavS16(const std::string& path, int channels, int rate, const std::vector<int16_t>& pcm, std::string* err) {
    std::vector<uint8_t> h;
    uint32_t bytes = (uint32_t)(pcm.size() * 2);
    tag(&h, "RIFF"); le32(&h, 36 + bytes); tag(&h, "WAVE"); tag(&h, "fmt "); le32(&h, 16);
    le16(&h, 1); le16(&h, (uint32_t)channels); le32(&h, (uint32_t)rate); le32(&h, (uint32_t)(rate * channels * 2));
    le16(&h, (uint32_t)(channels * 2)); le16(&h, 16); tag(&h, "data"); le32(&h, bytes);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { if (err) *err = "cannot write " + path; return false; }
    bool ok = fwrite(&h[0], 1, h.size(), f) == h.size();
    for (size_t i = 0; ok && i < pcm.size(); i += 4096) {  // little-endian on every target we build for
        size_t n = pcm.size() - i < 4096 ? pcm.size() - i : 4096;
        uint8_t buf[8192];
        for (size_t k = 0; k < n; k++) { buf[2 * k] = (uint8_t)pcm[i + k]; buf[2 * k + 1] = (uint8_t)((uint16_t)pcm[i + k] >> 8); }
        ok = fwrite(buf, 1, n * 2, f) == n * 2;
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok && err) *err = "write failed: " + path;
    return ok;
}

#ifdef MDD_HAVE_XMA

bool XmaDecoderAvailable() { return true; }

namespace {
struct Sink { std::vector<int16_t>* pcm; int channels; };
void onFrame(void* user, const float* const* planes, int ch, int n) {
    Sink* s = (Sink*)user;
    if (ch != s->channels) return;
    size_t at = s->pcm->size();
    s->pcm->resize(at + (size_t)ch * n);
    for (int i = 0; i < n; i++)
        for (int c = 0; c < ch; c++) (*s->pcm)[at + (size_t)i * ch + c] = FloatToS16(planes[c][i]);
}
}  // namespace

// Same input the ffmpeg CLI gives the decoder: 4096-byte packets (wav demuxer), then a drain.
bool XmaDecodeS16(const Xma2Info& info, const std::vector<uint8_t>& data, std::vector<int16_t>* pcm, std::string* err) {
    pcm->clear();
    uint8_t extra[34];
    Xma2Extradata(info, extra);
    char e[128] = {0};
    XmaDecoder* d = xma_open(info.channels, (int)info.rate, extra, e, (int)sizeof e);
    if (!d) { if (err) *err = e; return false; }
    Sink s = {pcm, info.channels};
    for (size_t pos = 0; pos < data.size(); pos += 4096) {
        size_t n = data.size() - pos < 4096 ? data.size() - pos : 4096;
        xma_send(d, &data[pos], (int)n, onFrame, &s);  // a bad packet is skipped, as the CLI does
    }
    xma_send(d, nullptr, 0, onFrame, &s);
    xma_close(d);
    if (pcm->empty()) { if (err) *err = "xma2: no samples decoded"; return false; }
    return true;
}

#else

bool XmaDecoderAvailable() { return false; }
bool XmaDecodeS16(const Xma2Info&, const std::vector<uint8_t>&, std::vector<int16_t>* pcm, std::string* err) {
    pcm->clear();
    if (err) *err = "built without the XMA2 decoder (MDD_HAVE_XMA)";
    return false;
}

#endif

}  // namespace x360conv
