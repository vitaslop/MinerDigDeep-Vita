#include "xma_audio.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef MDD_HAVE_XMA
#include "xma_api.h"
#endif

namespace x360conv {

static uint32_t rd32(const uint8_t* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

bool ParseXmaRiff(const std::vector<uint8_t>& r, Xma2Info* info, std::vector<uint8_t>* data, std::string* err) {
    if (r.size() < 12 || memcmp(&r[0], "RIFF", 4) != 0 || memcmp(&r[8], "WAVE", 4) != 0) { if (err) *err = "not a RIFF/WAVE file"; return false; }
    bool fmt = false, dat = false;
    for (size_t i = 12; i + 8 <= r.size();) {
        uint32_t n = rd32(&r[i + 4]);
        if (n > r.size() - i - 8) n = (uint32_t)(r.size() - i - 8);
        if (!memcmp(&r[i], "fmt ", 4) && n >= 52) {
            // back to the XNB's big-endian layout, then the one parser
            static const int sz[18] = {2, 2, 4, 4, 2, 2, 2, 2, 4, 4, 4, 4, 4, 4, 4, 1, 1, 2};
            std::vector<uint8_t> be(52);
            for (int k = 0, at = 0; k < 18; at += sz[k], k++)
                for (int b = 0; b < sz[k]; b++) be[at + b] = r[i + 8 + at + sz[k] - 1 - b];
            if (!ParseXma2Format(be, info, err)) return false;
            fmt = true;
        } else if (!memcmp(&r[i], "data", 4)) {
            data->assign(r.begin() + i + 8, r.begin() + i + 8 + n);
            dat = true;
        }
        i += 8 + n + (n & 1);
    }
    if (!fmt || !dat) { if (err) *err = "xma: missing fmt or data chunk"; return false; }
    if (info->channels < 1 || info->channels > 2) { if (err) *err = "xma: only mono/stereo supported"; return false; }
    return true;
}

// ---- resampler: 16-tap Blackman-windowed sinc, 256 phases (nearest), DC-normalised ----
namespace {
const int HALF = 8, TAPS = 2 * HALF, PHASES = 256;
const double kPi = 3.14159265358979323846;
struct Bank {
    float w[PHASES + 1][TAPS];
    float cutoff = -1;
    void build(float c) {
        cutoff = c;
        for (int p = 0; p <= PHASES; p++) {
            double frac = (double)p / PHASES, sum = 0;
            for (int t = 0; t < TAPS; t++) {
                double d = (t - (HALF - 1)) - frac;  // tap t sits at floor(pos) - HALF + 1 + t
                double x = d * c;
                double s = std::fabs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                double u = (d / HALF + 1) * 0.5;      // window over [-HALF, HALF]
                double win = (u <= 0 || u >= 1) ? 0 : 0.42 - 0.5 * std::cos(2 * kPi * u) + 0.08 * std::cos(4 * kPi * u);
                w[p][t] = (float)(s * win);
                sum += s * win;
            }
            for (int t = 0; t < TAPS; t++) w[p][t] = (float)(w[p][t] / sum);
        }
    }
};
Bank g_bank;  // rates differ by < 6% from 44.1k except one 22050 Hz sfx: one shared bank per cutoff, rebuilt on change
}  // namespace

void Resampler44k::Reset(int in_rate, int channels) {
    rate_ = in_rate;
    ch_ = channels < 2 ? 1 : 2;
    pass_ = in_rate == 44100;
    done_ = false;
    step_ = (double)in_rate / 44100.0;
    cutoff_ = in_rate > 44100 ? (float)(44100.0 / in_rate) : 1.0f;
    cutoff_ *= 0.97f;  // a little below Nyquist: the window's transition band
    for (int c = 0; c < 2; c++) in_[c].clear();
    pos_ = 0;
    if (!pass_) {
        for (int c = 0; c < ch_; c++) in_[c].assign(HALF - 1, 0.0f);  // history before the first sample
        pos_ = HALF - 1;
        if (g_bank.cutoff != cutoff_) g_bank.build(cutoff_);
    }
}

void Resampler44k::Push(const float* const* planes, int n) {
    for (int c = 0; c < ch_; c++) in_[c].insert(in_[c].end(), planes[c], planes[c] + n);
}

void Resampler44k::Finish() {
    if (done_) return;
    done_ = true;
    if (!pass_) for (int c = 0; c < ch_; c++) in_[c].insert(in_[c].end(), HALF + 1, 0.0f);  // let the tail out
}

int Resampler44k::Pending() const {
    if (pass_) return (int)in_[0].size();
    double last = (double)in_[0].size() - HALF - 1;  // need floor(pos) + HALF < size
    if (done_) last = (double)in_[0].size() - HALF - 1;
    return last < pos_ ? 0 : (int)((last - pos_) / step_) + 1;
}

int Resampler44k::Pull(int16_t* dst, int max_frames) {
    int n = 0;
    if (pass_) {
        n = std::min(max_frames, (int)in_[0].size());
        for (int i = 0; i < n; i++) {
            int16_t l = FloatToS16(in_[0][i]);
            dst[2 * i] = l;
            dst[2 * i + 1] = ch_ == 2 ? FloatToS16(in_[1][i]) : l;
        }
        for (int c = 0; c < ch_; c++) in_[c].erase(in_[c].begin(), in_[c].begin() + n);
        return n;
    }
    const double size = (double)in_[0].size();
    while (n < max_frames && std::floor(pos_) + HALF < size) {
        size_t base = (size_t)std::floor(pos_);
        int ph = (int)std::lround((pos_ - (double)base) * PHASES);
        const float* w = g_bank.w[ph];
        for (int c = 0; c < ch_; c++) {
            const float* s = &in_[c][base - (HALF - 1)];
            float acc = 0;
            for (int t = 0; t < TAPS; t++) acc += s[t] * w[t];
            dst[2 * n + c] = FloatToS16(acc);
        }
        if (ch_ == 1) dst[2 * n + 1] = dst[2 * n];
        n++;
        pos_ += step_;
    }
    size_t drop = (size_t)std::floor(pos_) >= (size_t)(HALF - 1) ? (size_t)std::floor(pos_) - (HALF - 1) : 0;
    if (drop > in_[0].size()) drop = in_[0].size();
    if (drop > 4096) {  // trim consumed input now and then
        for (int c = 0; c < ch_; c++) in_[c].erase(in_[c].begin(), in_[c].begin() + drop);
        pos_ -= (double)drop;
    }
    return n;
}

}  // namespace x360conv

using namespace x360conv;

#ifdef MDD_HAVE_XMA
namespace {

bool readFile(const char* path, std::vector<uint8_t>* d) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d->resize(n > 0 ? (size_t)n : 0);
    bool ok = n > 0 && fread(&(*d)[0], 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    return ok;
}

struct XStream {
    Xma2Info info;
    std::vector<uint8_t> data;
    XmaDecoder* dec = nullptr;
    size_t pos = 0;
    bool drained = false;
    Resampler44k rs;
    bool open() {
        uint8_t extra[34];
        Xma2Extradata(info, extra);
        char e[128];
        if (dec) xma_close(dec);
        dec = xma_open(info.channels, (int)info.rate, extra, e, (int)sizeof e);
        pos = 0;
        drained = false;
        rs.Reset((int)info.rate, info.channels);
        return dec != nullptr;
    }
    static void onFrame(void* u, const float* const* planes, int ch, int n) {
        XStream* s = (XStream*)u;
        if (ch == s->info.channels) s->rs.Push(planes, n);
    }
    // Same packets as XmaDecodeS16 (4096 bytes, then a drain), fed only as far as the reader needs.
    int read(int16_t* dst, int frames) {
        while (rs.Pending() < frames && !drained) {
            if (pos < data.size()) {
                size_t n = data.size() - pos < 4096 ? data.size() - pos : 4096;
                xma_send(dec, &data[pos], (int)n, onFrame, this);
                pos += n;
            } else {
                xma_send(dec, nullptr, 0, onFrame, this);
                rs.Finish();
                drained = true;
            }
        }
        return rs.Pull(dst, frames);
    }
};

XStream* openX(const char* path) {
    std::vector<uint8_t> riff;
    if (!readFile(path, &riff)) return nullptr;
    XStream* s = new XStream;
    std::string err;
    if (!ParseXmaRiff(riff, &s->info, &s->data, &err) || !s->open()) { if (s->dec) xma_close(s->dec); delete s; return nullptr; }
    return s;
}
void closeX(void* u) {
    XStream* s = (XStream*)u;
    if (s->dec) xma_close(s->dec);
    delete s;
}

}  // namespace

int x360_xma_open_stream(const char* path, MixSource* src) {
    XStream* s = openX(path);
    if (!s) return -1;
    src->user = s;
    src->read = [](void* u, int16_t* dst, int frames) { return ((XStream*)u)->read(dst, frames); };
    src->rewind = [](void* u) { return ((XStream*)u)->open() ? 0 : -1; };
    src->close = closeX;
    return 0;
}

int x360_xma_load_clip(const char* path, MixClip* out) {
    XStream* s = openX(path);
    if (!s) return -1;
    // output length is known up front: samples_encoded at most, resampled; grow if the decoder gives more
    size_t cap = (size_t)((double)s->info.samples_encoded * 44100.0 / s->info.rate) + 4096;
    int16_t* buf = (int16_t*)malloc(cap * 2 * sizeof(int16_t));
    size_t frames = 0;
    while (buf) {
        if (frames + 4096 > cap) {
            cap *= 2;
            int16_t* nb = (int16_t*)realloc(buf, cap * 2 * sizeof(int16_t));
            if (!nb) { free(buf); buf = nullptr; break; }
            buf = nb;
        }
        int n = s->read(buf + frames * 2, 4096);
        if (n <= 0) break;
        frames += (size_t)n;
    }
    closeX(s);
    if (!buf || frames == 0) { free(buf); return -1; }
    out->data = buf;
    out->frames = (int)frames;
    return 0;
}

#else

int x360_xma_open_stream(const char*, MixSource*) { return -1; }
int x360_xma_load_clip(const char*, MixClip*) { return -1; }

#endif
