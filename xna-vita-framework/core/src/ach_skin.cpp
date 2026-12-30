// FW: achievements (origin: framework). Skin folder reader, keyframe timeline and layout (see ach_skin.h). Every number of the file is
// range checked while it is read, so nothing behind the parser has to trust it.
#include <xna/ach_skin.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace xna {
namespace {

const size_t kMaxText = 1024 * 1024, kMaxSound = 4 * 1024 * 1024, kMaxPixels = 4 * 1024 * 1024, kMaxQuads = 8192;
const int kMaxSheet = 1024, kMaxSheets = 16, kMaxFonts = 8, kMaxGlyphs = 4096, kMaxElements = 256, kMaxKeys = 20000, kMaxFrame = 36000;
const int kMaxRows = 20, kMaxLoops = 1000;  // rows and columns
const float kMaxNumber = 100000.0f, kMaxPopupSeconds = 60.0f;
const int kSelected = 8;  // "when" bit beside AchSkinFields::Normal / Locked / Secret

const char* const kPositions[9] = {"bottomcenter", "bottomleft", "bottomright", "center", "centerleft", "centerright",
                                   "topcenter", "topleft", "topright"};  // order of xna::NotificationPosition

// Without exceptions a failed resize aborts, so ask first (volatile: GCC drops an unused malloc/free pair).
bool CanHold(size_t bytes) {
    void* volatile probe = std::malloc(bytes);
    if (!probe) return false;
    std::free(probe);
    return true;
}

bool ReadAll(const std::string& path, size_t cap, std::string* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    const long size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
    bool ok = size >= 0 && (unsigned long)size <= cap && std::fseek(f, 0, SEEK_SET) == 0 && CanHold((size_t)size + 1);
    if (ok) {
        out->resize((size_t)size);
        ok = size == 0 || std::fread(&(*out)[0], 1, (size_t)size, f) == (size_t)size;
    }
    std::fclose(f);
    return ok;
}

// Only files inside the folder.
bool SafeName(const std::string& n) {
    return !n.empty() && n.size() <= 100 && n[0] != '/' && n.find("..") == std::string::npos && n.find_first_of(":\\") == std::string::npos &&
           n.find('\0') == std::string::npos;
}

unsigned Le16(const std::string& s, size_t i) { return (unsigned)(uint8_t)s[i] | (unsigned)(uint8_t)s[i + 1] << 8; }
uint32_t Le32(const std::string& s, size_t i) { return (uint32_t)Le16(s, i) | (uint32_t)Le16(s, i + 2) << 16; }

// TGA, 24 or 32 bit true colour, plain or run-length packed.
bool ReadTga(const std::string& path, AchSkinPicture* p, std::string* why) {
    std::string s;
    if (!ReadAll(path, (size_t)kMaxSheet * kMaxSheet * 5 + 1024, &s)) { *why = "cannot read"; return false; }
    if (s.size() < 18) { *why = "cut off"; return false; }
    const int type = (uint8_t)s[2], bpp = (uint8_t)s[16], desc = (uint8_t)s[17];
    const int w = (int)Le16(s, 12), h = (int)Le16(s, 14);
    if (s[1] != 0 || (type != 2 && type != 10) || (bpp != 24 && bpp != 32) || (desc & 0xD0)) { *why = "not a 24/32 bit TGA"; return false; }
    if (w < 1 || h < 1 || w > kMaxSheet || h > kMaxSheet) { *why = "size not 1..1024"; return false; }
    const size_t count = (size_t)w * h, bytes = (size_t)bpp / 8;
    if (!CanHold(count * 4)) { *why = "out of memory"; return false; }
    p->w = w;
    p->h = h;
    p->rgba.assign(count * 4, 255);
    size_t in = 18 + (size_t)(uint8_t)s[0], done = 0;
    const auto put = [&](size_t from) {
        const size_t y = done / (size_t)w, x = done % (size_t)w;
        uint8_t* o = &p->rgba[(((desc & 0x20) ? y : (size_t)h - 1 - y) * (size_t)w + x) * 4];
        o[0] = (uint8_t)s[from + 2];
        o[1] = (uint8_t)s[from + 1];
        o[2] = (uint8_t)s[from];
        if (bytes == 4) o[3] = (uint8_t)s[from + 3];
        done++;
    };
    while (done < count) {
        size_t run = count;
        bool repeat = false;
        if (type == 10) {
            if (in >= s.size()) break;
            const int head = (uint8_t)s[in++];
            run = std::min((size_t)(head & 127) + 1, count - done);
            repeat = (head & 128) != 0;
        }
        const size_t need = repeat ? bytes : run * bytes;
        if (in > s.size() || s.size() - in < need) break;
        for (size_t i = 0; i < run; i++) put(repeat ? in : in + i * bytes);
        in += need;
    }
    if (done < count) { *why = "cut off"; return false; }
    return true;
}

bool ReadWav(const std::string& path, std::vector<int16_t>* pcm, int* channels, int* rate, std::string* why) {
    std::string s;
    if (!ReadAll(path, kMaxSound, &s)) { *why = "cannot read, or over 4 MB"; return false; }
    if (s.size() < 12 || s.compare(0, 4, "RIFF") || s.compare(8, 4, "WAVE")) { *why = "not a WAV"; return false; }
    int ch = 0, hz = 0;
    for (size_t at = 12; s.size() - at >= 8;) {
        const size_t len = Le32(s, at + 4), body = at + 8;
        if (len > s.size() - body) break;
        if (!s.compare(at, 4, "fmt ")) {
            if (len < 16 || Le16(s, body) != 1 || Le16(s, body + 14) != 16) { *why = "not PCM16"; return false; }
            ch = (int)Le16(s, body + 2);
            const uint32_t r = Le32(s, body + 4);
            if (ch < 1 || ch > 2 || r < 8000 || r > 48000) { *why = "needs 1-2 channels, 8000-48000 Hz"; return false; }
            hz = (int)r;
        } else if (!s.compare(at, 4, "data") && ch) {
            const size_t frames = len / 2 / (size_t)ch;
            if (!frames) break;
            if (!CanHold(len)) { *why = "out of memory"; return false; }
            pcm->resize(frames * (size_t)ch);
            std::memcpy(pcm->data(), s.data() + body, pcm->size() * 2);
            *channels = ch;
            *rate = hz;
            return true;
        }
        const size_t next = len + (len & 1);
        if (next > s.size() - body) break;
        at = body + next;
    }
    *why = "cut off or no sound data";
    return false;
}

int NextCp(const std::string& s, size_t* i) {
    const unsigned char c = (unsigned char)s[(*i)++];
    if (c < 0x80) return c;
    int n = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
    if (!n) return '?';
    int cp = c & (0x3F >> n);
    while (n--) {
        if (*i >= s.size() || ((unsigned char)s[*i] & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | ((unsigned char)s[(*i)++] & 0x3F);
    }
    return cp;
}

struct Token { std::string s; bool quoted; };

// false = an open quote
bool Split(const std::string& line, std::vector<Token>* out) {
    out->clear();
    for (size_t i = 0; i < line.size();) {
        if (line[i] == ' ' || line[i] == '\t') { i++; continue; }
        if (line[i] == '#') break;
        Token t;
        t.quoted = line[i] == '"';
        if (t.quoted) {
            for (i++;; i++) {
                if (i >= line.size()) return false;
                if (line[i] == '"') break;
                if (line[i] == '\\' && i + 1 < line.size()) i++;
                t.s += line[i];
            }
            i++;
        } else {
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') t.s += line[i++];
        }
        out->push_back(t);
    }
    return true;
}

bool Number(const std::string& s, float lo, float hi, float* v) {
    if (s.empty()) return false;
    char* end = nullptr;
    const float f = std::strtof(s.c_str(), &end);
    if (end != s.c_str() + s.size() || !(f >= lo && f <= hi)) return false;  // NaN fails too
    *v = f;
    return true;
}

bool Whole(const std::string& s, int lo, int hi, int* v) {
    if (s.empty()) return false;
    char* end = nullptr;
    const bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    const long n = std::strtol(s.c_str(), &end, hex ? 16 : 10);
    if (end != s.c_str() + s.size() || n < lo || n > hi) return false;
    *v = (int)n;
    return true;
}

// 0xAARRGGBB
bool ReadColour(const std::string& s, uint32_t* v) {
    if (s.size() != 10 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X') || s.find_first_not_of("0123456789abcdefABCDEF", 2) != std::string::npos) return false;
    *v = (uint32_t)std::strtoul(s.c_str() + 2, nullptr, 16);
    return true;
}

int Word(const std::string& s, const char* const* words, int n) {
    for (int i = 0; i < n; i++)
        if (s == words[i]) return i;
    return -1;
}

std::string Fill(const std::string& text, const AchSkinFields& f) {
    const struct { const char* key; const std::string& value; } all[] = {
        {"{name}", f.name}, {"{score}", f.score}, {"{description}", f.description}, {"{date}", f.date}, {"{earned}", f.earned},
        {"{total}", f.total}, {"{title}", f.title}, {"{line}", f.line}, {"{gamerscore}", f.gamerscore}, {"{gamertotal}", f.gamertotal}};
    std::string out;
    for (size_t i = 0; i < text.size() && out.size() < 4096;) {
        bool hit = false;
        if (text[i] == '{')
            for (const auto& a : all)
                if (!text.compare(i, std::strlen(a.key), a.key)) {
                    out += a.value;
                    i += std::strlen(a.key);
                    hit = true;
                    break;
                }
        if (!hit) out += text[i++];
    }
    return out;
}

}  // namespace

// ---- reading ----

struct AchSkin::Parser {
    AchSkin& s;
    const std::string dir;
    std::string error;
    SceneData* scene = nullptr;
    size_t pixels = 0;
    int keys = 0, unknown = 0;
    bool popupOnly = false, passing = false;
    struct Loop { std::string from, to; int count = 0; } loops[2];

    Parser(AchSkin& skin, const std::string& d) : s(skin), dir(d) {}

    bool Bad(const std::string& why) { error = why; return false; }

    int Sheet(const std::string& name) const {
        for (size_t i = 0; i < s.sheetNames_.size(); i++)
            if (!name.empty() && s.sheetNames_[i] == name) return (int)i;
        return -1;
    }
    int ElementIndex(const std::string& id) const {
        for (size_t i = 0; i < scene->elements.size(); i++)
            if (scene->elements[i].id == id) return (int)i;
        return -1;
    }

    bool AddSheet(const std::string& name, const std::string& file) {
        if (!SafeName(file)) return Bad("bad file name " + file);
        if ((int)s.sheets_.size() >= kMaxSheets) return Bad("too many sheets");
        AchSkinPicture p;
        std::string why;
        if (!ReadTga(dir + "/" + file, &p, &why)) return Bad(file + ": " + why);
        pixels += (size_t)p.w * p.h;
        if (pixels > kMaxPixels) return Bad("sheets hold over 4 million pixels together");
        s.sheets_.push_back(std::move(p));
        s.sheetNames_.push_back(name);
        return true;
    }

    bool AddFont(const std::string& name, const std::string& file) {
        if (!SafeName(file)) return Bad("bad file name " + file);
        if ((int)s.fonts_.size() >= kMaxFonts) return Bad("too many fonts");
        std::string text;
        if (!ReadAll(dir + "/" + file, kMaxText, &text)) return Bad(file + ": cannot read, or over 1 MB");
        Font f;
        f.name = name;
        f.sheet = -1;
        std::vector<Token> t;
        int no = 0;
        for (size_t at = 0; at < text.size();) {
            const std::string line = NextLine(text, &at);
            no++;
            const std::string where = file + " line " + std::to_string(no) + ": ";
            if (!Split(line, &t)) return Bad(where + "open quote");
            if (t.empty()) continue;
            if (t[0].s == "sheet" && t.size() == 2 && f.sheet < 0) {
                if (!AddSheet("", t[1].s)) return false;
                f.sheet = (int)s.sheets_.size() - 1;
            } else if (t[0].s == "size" && t.size() == 2) {
                if (!Number(t[1].s, 1, 1000, &f.size)) return Bad(where + "bad size");
            } else if (t[0].s == "line" && t.size() == 2) {
                if (!Number(t[1].s, 1, 1000, &f.line)) return Bad(where + "bad line height");
            } else if (t[0].s == "glyph" && t.size() == 9) {
                Glyph g;
                if (f.sheet < 0) return Bad(where + "glyph before sheet");
                const AchSkinPicture& p = s.sheets_[(size_t)f.sheet];
                if ((int)f.glyphs.size() >= kMaxGlyphs) return Bad(where + "too many glyphs");
                if (!Whole(t[1].s, 1, 0x10FFFF, &g.cp) || !Number(t[2].s, 0, (float)p.w, &g.x) || !Number(t[3].s, 0, (float)p.h, &g.y) ||
                    !Number(t[4].s, 0, (float)p.w - g.x, &g.w) || !Number(t[5].s, 0, (float)p.h - g.y, &g.h) ||
                    !Number(t[6].s, -1000, 1000, &g.xo) || !Number(t[7].s, -1000, 1000, &g.yo) || !Number(t[8].s, 0, 1000, &g.adv))
                    return Bad(where + "bad glyph");
                f.glyphs.push_back(g);
            } else {
                return Bad(where + "not understood");
            }
        }
        if (f.sheet < 0 || f.size <= 0 || f.line <= 0 || f.glyphs.empty()) return Bad(file + ": needs sheet, size, line and glyphs");
        std::sort(f.glyphs.begin(), f.glyphs.end(), [](const Glyph& a, const Glyph& b) { return a.cp < b.cp; });
        for (size_t i = 1; i < f.glyphs.size(); i++)
            if (f.glyphs[i].cp == f.glyphs[i - 1].cp) return Bad(file + ": glyph " + std::to_string(f.glyphs[i].cp) + " twice");
        s.fonts_.push_back(std::move(f));
        return true;
    }

    static std::string NextLine(const std::string& text, size_t* at) {
        size_t e = text.find('\n', *at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(*at, e - *at);
        *at = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return line;
    }

    static bool Rect(const std::vector<Token>& t, size_t at, Element* e) {
        return Number(t[at].s, -kMaxNumber, kMaxNumber, &e->x) && Number(t[at + 1].s, -kMaxNumber, kMaxNumber, &e->y) &&
               Number(t[at + 2].s, 0, kMaxNumber, &e->w) && Number(t[at + 3].s, 0, kMaxNumber, &e->h);
    }

    bool AddElement(const std::vector<Token>& t) {
        const std::string& k = t[0].s;
        const size_t want = k == "group" ? 7 : 12;
        if (t.size() != want) return Bad(k + " needs " + std::to_string(want - 1) + " values");
        if ((int)scene->elements.size() >= kMaxElements) return Bad("too many elements");
        Element e;
        e.id = t[1].s;
        if (e.id.empty() || e.id == "-" || ElementIndex(e.id) >= 0) return Bad("id " + e.id + " empty or used twice");
        if (t[2].s != "-") {  // parents come first, so a circle cannot be written
            e.parent = ElementIndex(t[2].s);
            if (e.parent < 0) return Bad("parent " + t[2].s + " not above this line");
        }
        if (k == "group") {
            if (!Rect(t, 3, &e)) return Bad("bad rectangle");
        } else if (k == "image") {
            e.kind = Image;
            if (t[3].s == "{icon}") {
                e.source = kAchSkinIcon;
                s.usesIcon_ = true;
            } else {
                e.source = Sheet(t[3].s);
                if (e.source < 0) return Bad("no sheet " + t[3].s + " above this line");
                const AchSkinPicture& p = s.sheets_[(size_t)e.source];
                if (!Number(t[4].s, 0, (float)p.w, &e.sx) || !Number(t[5].s, 0, (float)p.h, &e.sy) ||
                    !Number(t[6].s, 0, (float)p.w - e.sx, &e.sw) || !Number(t[7].s, 0, (float)p.h - e.sy, &e.sh))
                    return Bad("source rectangle outside the sheet");
            }
            if (!Rect(t, 8, &e)) return Bad("bad rectangle");
        } else {
            static const char* const aligns[3] = {"left", "center", "right"};
            e.kind = Text;
            e.source = -1;
            for (size_t i = 0; i < s.fonts_.size(); i++)
                if (s.fonts_[i].name == t[3].s) e.source = (int)i;
            if (e.source < 0) return Bad("no font " + t[3].s + " above this line");
            e.align = Word(t[5].s, aligns, 3);
            if (!Number(t[4].s, 1, 1000, &e.size) || e.align < 0 || !ReadColour(t[6].s, &e.colour) || !Rect(t, 7, &e) || !t[11].quoted)
                return Bad("bad text line");
            e.text = t[11].s;
        }
        scene->elements.push_back(std::move(e));
        return true;
    }

    bool AddKey(const std::vector<Token>& t) {
        static const char* const names[kProperties] = {"position", "scale", "rotation", "turn", "opacity", "colour", "show"};
        static const int arity[kProperties] = {2, 2, 1, 1, 1, 1, 1};
        if (t.size() < 5) return Bad("key needs id, property, frame and value");
        const int at = ElementIndex(t[1].s);
        if (at < 0) return Bad("no element " + t[1].s + " above this line");
        const int p = Word(t[2].s, names, kProperties);
        if (p < 0) {  // like an unknown key: ignored
            Unknown("key property " + t[2].s);
            return true;
        }
        Key k;
        const size_t after = 4 + (size_t)arity[p];
        if (t.size() < after || !Whole(t[3].s, 0, kMaxFrame, &k.frame)) return Bad("bad key frame or value count");
        if (p == Colour) {
            if (!ReadColour(t[4].s, &k.colour)) return Bad("colour must be 0xAARRGGBB");
        } else {
            const bool unit = p == Opacity || p == Show;
            const float limit = unit ? 1.0f : p == Scale ? 100.0f : kMaxNumber;
            for (int i = 0; i < arity[p]; i++)
                if (!Number(t[4 + (size_t)i].s, unit ? 0 : -limit, limit, &k.v[i])) return Bad("bad key value");
        }
        if (t.size() > after) {
            const std::string& w = t[after].s;
            if (w == "step" && t.size() == after + 1) {
                k.easing = Step;
            } else if (w == "ease" && t.size() == after + 4) {
                k.easing = Eased;
                if (!Number(t[after + 1].s, -100, 100, &k.easeIn) || !Number(t[after + 2].s, -100, 100, &k.easeOut) ||
                    !Number(t[after + 3].s, 0, 100, &k.easeScale))
                    return Bad("ease needs in and out -100..100, scale 0..100");
            } else if (w != "linear" || t.size() != after + 1) {
                return Bad("bad easing");
            }
        }
        if (p == Show) k.easing = Step;
        if (++keys > kMaxKeys) return Bad("too many keys");
        std::vector<Key>& list = scene->elements[(size_t)at].keys[p];
        if (!list.empty() && list.back().frame >= k.frame) return Bad("key frames must rise");
        list.push_back(k);
        return true;
    }

    void Unknown(const std::string& what) {
        if (++unknown > 5) return;
        std::string clean;
        for (char c : what.substr(0, 40)) clean += c >= 32 && c < 127 ? c : '?';
        s.notes_ += (s.notes_.empty() ? "" : ", ") + clean;
    }

    bool Line(const std::vector<Token>& t) {
        const std::string& k = t[0].s;
        const size_t n = t.size();
        if (passing && k != "fps") return true;  // fps counts for both scenes wherever it stands
        if (k == "size") {
            float w, h;  // before the first scene: for both; inside one: for that one
            if (n != 3 || !Number(t[1].s, 16, 4096, &w) || !Number(t[2].s, 16, 4096, &h)) return Bad("bad size");
            for (SceneData& c : s.scenes_)
                if (!scene || scene == &c) { c.width = w; c.height = h; }
            return true;
        } else if (k == "fps") {
            return (n == 2 && Whole(t[1].s, 1, 240, &s.fps_)) || Bad("fps must be 1..240");
        } else if (k == "sheet") {
            if (n != 3 || t[1].s.empty() || t[1].s == "{icon}" || Sheet(t[1].s) >= 0) return Bad("bad sheet line, or name used twice");
            return AddSheet(t[1].s, t[2].s);
        } else if (k == "font") {
            if (n != 3) return Bad("bad font line");
            for (const Font& f : s.fonts_)
                if (f.name == t[1].s) return Bad("font " + t[1].s + " twice");
            return AddFont(t[1].s, t[2].s);
        } else if (k == "sound") {
            if (n != 3) return Bad("bad sound line");
            if (t[1].s != "unlock") { Unknown("sound " + t[1].s); return true; }
            if (!SafeName(t[2].s)) return Bad("bad file name " + t[2].s);
            std::string why;
            return ReadWav(dir + "/" + t[2].s, &s.pcm_, &s.channels_, &s.rate_, &why) || Bad(t[2].s + ": " + why);
        } else if (k == "scene") {
            static const char* const names[2] = {"popup", "list"};
            const int i = n == 2 ? Word(t[1].s, names, 2) : -1;
            if (i < 0 || s.scenes_[i].present) return Bad("scene must be popup or list, once each");
            if (i == List && popupOnly && s.scenes_[Popup].present) return passing = true;
            scene = &s.scenes_[i];
            scene->present = true;
            return true;
        }
        static const char* const inScene[] = {"image", "text", "group", "pivot", "edge", "when", "key", "mark", "end", "loop", "anchor", "row", "fit", "clip", "grid"};
        const int what = Word(k, inScene, 15);
        if (what < 0) { Unknown(k); return true; }
        if (!scene) return Bad(k + " before scene");
        if (what < 3) return AddElement(t);
        if (what == 6) return AddKey(t);
        if (what == 7) {  // mark NAME FRAME
            Mark m;
            if (n != 3 || !Whole(t[2].s, 0, kMaxFrame, &m.frame) || scene->marks.size() >= 256) return Bad("bad mark");
            m.name = t[1].s;
            scene->marks.push_back(m);
            return true;
        }
        if (what == 8) return (n == 2 && Whole(t[1].s, 1, kMaxFrame, &scene->end)) || Bad("bad end");
        if (what == 9) {  // loop FROM TO [TIMES]
            Loop& l = loops[scene == &s.scenes_[List]];
            l.count = scene == &s.scenes_[Popup] ? kAchSkinHoldLoops : 0;
            if ((n != 3 && n != 4) || !l.from.empty() || (n == 4 && !Whole(t[3].s, 0, kMaxLoops, &l.count))) return Bad("bad loop, or a second one");
            l.from = t[1].s;
            l.to = t[2].s;
            return true;
        }
        if (what == 10) {  // anchor POSITION x y
            const int p = n == 4 ? Word(t[1].s, kPositions, 9) : -1;
            if (p < 0 || scene != &s.scenes_[Popup]) return Bad("bad anchor (pop-up scene only)");
            Anchor& a = scene->anchors[p];
            a.set = true;
            return (Number(t[2].s, -kMaxNumber, kMaxNumber, &a.x) && Number(t[3].s, -kMaxNumber, kMaxNumber, &a.y)) || Bad("bad anchor");
        }
        const int at = n > 1 ? ElementIndex(t[1].s) : -1;
        if (at < 0) return Bad(k + ": no such element above this line");
        Element& e = scene->elements[(size_t)at];
        if (what == 3)
            return (n == 4 && Number(t[2].s, -kMaxNumber, kMaxNumber, &e.pivotX) && Number(t[3].s, -kMaxNumber, kMaxNumber, &e.pivotY)) || Bad("bad pivot");
        if (what == 4) {  // edge ID fill | edge ID top|middle|bottom left|center|right
            static const char* const vs[3] = {"top", "middle", "bottom"};
            static const char* const hs[3] = {"left", "center", "right"};
            if (e.parent >= 0 || scene != &s.scenes_[List]) return Bad("edge is for elements without a parent in the list scene");
            if (n == 3 && t[2].s == "fill") { e.fill = true; return true; }
            e.edgeV = n == 4 ? Word(t[2].s, vs, 3) : -1;
            e.edgeH = n == 4 ? Word(t[3].s, hs, 3) : -1;
            return (e.edgeV >= 0 && e.edgeH >= 0) || Bad("bad edge");
        }
        if (what == 5) {  // when ID STATE..
            static const char* const states[8] = {"normal", "locked", "secret", "selected", "nopicture", "above", "below", "empty"};
            for (size_t i = 2; i < n; i++) {
                const int w = Word(t[i].s, states, 8);
                if (w < 0) return Bad("bad state " + t[i].s);
                e.when |= 1 << w;
            }
            return n > 2 || Bad("when needs a state");
        }
        if (what == 12) {  // fit ID X W TEXT-ID..
            if (n < 5 || !e.fitTo.empty() || !Number(t[2].s, -100, 100, &e.fitX) || !Number(t[3].s, 0, 100, &e.fitW)) return Bad("bad fit, or a second one");
            for (size_t i = 4; i < n; i++) {
                const int text = ElementIndex(t[i].s);
                if (text < 0 || scene->elements[(size_t)text].kind != Text) return Bad("fit: no text " + t[i].s + " above this line");
                e.fitTo.push_back(text);
            }
            return true;
        }
        if (what == 13) {  // clip ID
            if (n != 2 || e.kind != Group) return Bad("clip needs a group");
            e.clip = true;
            return true;
        }
        if (what == 14) {  // grid ID COLUMNS ROWS STEP-X STEP-Y
            if (n != 6 || scene != &s.scenes_[List] || scene->row >= 0 || e.kind != Group || !Whole(t[2].s, 1, kMaxRows, &scene->cols) ||
                !Whole(t[3].s, 1, kMaxRows, &scene->rows) || !Number(t[4].s, -kMaxNumber, kMaxNumber, &scene->colStep) ||
                !Number(t[5].s, -kMaxNumber, kMaxNumber, &scene->rowStep))
                return Bad("bad grid (one group of the list scene, 1..20 columns and rows)");
            scene->row = at;
            return true;
        }
        // row ID COUNT STEP
        if (n != 4 || scene != &s.scenes_[List] || scene->row >= 0 || e.kind != Group || !Whole(t[2].s, 1, kMaxRows, &scene->rows) ||
            !Number(t[3].s, -kMaxNumber, kMaxNumber, &scene->rowStep))
            return Bad("bad row (one group of the list scene, 1..20 rows)");
        scene->row = at;
        return true;
    }

    bool Finish() {
        if (!s.scenes_[Popup].present && !s.scenes_[List].present) return Bad("no scene");
        for (int i = 0; i < 2; i++) {
            SceneData& c = s.scenes_[i];
            if (!c.present) continue;
            const std::string name = i == Popup ? "pop-up: " : "list: ";
            if (c.elements.empty()) return Bad(name + "no elements");
            if (!c.end) {
                if (i == Popup) return Bad(name + "no end");
                for (const Element& e : c.elements)
                    for (const std::vector<Key>& k : e.keys)
                        if (!k.empty()) c.end = std::max(c.end, k.back().frame);
            }
            if (!loops[i].from.empty()) {
                int from = -1, to = -1;
                for (const Mark& m : c.marks) {
                    if (m.name == loops[i].from) from = m.frame;
                    if (m.name == loops[i].to) to = m.frame;
                }
                if (from < 0 || to <= from || to > c.end) return Bad(name + "loop marks missing or not in order");
                if (i == Popup && loops[i].count < 1) return Bad(name + "an endless loop would never close it");
                c.loopFrom = from;
                c.loopTo = to;
                c.loopCount = loops[i].count;
            }
            for (size_t e = 0; e < c.elements.size(); e++) {
                const int p = c.elements[e].parent;
                c.elements[e].inRow = (int)e == c.row || (p >= 0 && c.elements[(size_t)p].inRow);
            }
        }
        if (s.Has(Popup) && s.PopupSeconds() > kMaxPopupSeconds) return Bad("pop-up: longer than 60 s");
        return true;
    }

    bool Run() {
        if (FILE* f = std::fopen((dir + "/skin.txt").c_str(), "rb")) std::fclose(f);
        else return Bad("no skin.txt");
        std::string text;
        if (!ReadAll(dir + "/skin.txt", kMaxText, &text)) return Bad("skin.txt cannot be read, or over 1 MB");
        std::vector<Token> t;
        size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
        for (int no = 1; at < text.size(); no++) {
            const std::string line = NextLine(text, &at);
            if (!Split(line, &t)) error = "open quote";
            else if (t.empty() || Line(t)) continue;
            error = "skin.txt line " + std::to_string(no) + ": " + error;
            return false;
        }
        return Finish();
    }
};

std::string AchSkin::Folder(const std::string& named, const std::string& root) {
    if (!named.empty()) return named;
    const std::string base = root + "/ach360/";
    std::string era;
    if (FILE* f = std::fopen((base + "active.txt").c_str(), "rb")) {
        char line[80];
        const size_t n = std::fread(line, 1, sizeof line, f);
        std::fclose(f);
        era.assign(line, n);
        const size_t end = era.find('\n');
        if (end != std::string::npos) era.resize(end);
        else if (n == sizeof line) era.clear();  // longer than any era name
        while (!era.empty() && (era.back() == '\r' || era.back() == ' ')) era.pop_back();
        if (era.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::string::npos) era.clear();
    }
    if (!era.empty()) return base + era;
    FILE* f = std::fopen((base + "default/skin.txt").c_str(), "rb");
    if (!f) return std::string();
    std::fclose(f);
    return base + "default";
}

bool AchSkin::Load(const std::string& dir, std::string* error, bool popupOnly) {
    Clear();
    Parser p(*this, dir);
    p.popupOnly = popupOnly;
    if (p.Run()) return true;
    if (error) {
        error->clear();
        for (char c : p.error.substr(0, 200)) *error += (unsigned char)c < 32 ? '?' : c;  // one line whatever the file holds
    }
    Clear();
    return false;
}

void AchSkin::Clear() { *this = AchSkin(); }

void AchSkin::DropPixels() {
    for (AchSkinPicture& p : sheets_) std::vector<uint8_t>().swap(p.rgba);
}

void AchSkin::DropSound() { std::vector<int16_t>().swap(pcm_); }

void AchSkin::Move(int columns, int rows, int count, int dx, int dy, int pages, int* selected, int* first) {
    if (count < 1) { *selected = *first = 0; return; }
    const int last = (count - 1) / columns, at = std::max(0, std::min(count - 1, *selected));
    const int column = std::max(0, std::min(columns - 1, at % columns + dx)), row = std::max(0, std::min(last, at / columns + dy + pages * rows));
    *selected = std::min(row * columns + column, count - 1);
    int top = std::max(*first / columns, row - rows + 1);
    top = std::max(0, std::min(std::min(top, row), last - rows + 1));
    *first = top * columns;
}

// ---- time ----

float AchSkin::PopupSeconds() const {
    const SceneData& c = scenes_[Popup];
    return (float)(c.end + (c.loopTo - c.loopFrom) * (c.loopCount - 1)) / (float)fps_;
}

float AchSkin::StillSeconds() const {
    const SceneData& c = scenes_[Popup];
    for (const Mark& m : c.marks)
        if (m.name == "still" && m.frame <= c.end)
            return (float)(m.frame + (c.loopTo && m.frame >= c.loopTo ? (c.loopTo - c.loopFrom) * (c.loopCount - 1) : 0)) / (float)fps_;
    return PopupSeconds() * 0.5f;
}

double AchSkin::FrameAt(Scene s, double seconds) const {
    const SceneData& c = scenes_[s];
    double f = seconds > 0 ? seconds * fps_ : 0;
    if (c.loopTo && f >= c.loopFrom) {
        const double len = c.loopTo - c.loopFrom, in = f - c.loopFrom;
        if (!c.loopCount || in < len * c.loopCount) return c.loopFrom + std::fmod(in, len);
        f -= len * (c.loopCount - 1);
    }
    return f < c.end ? f : c.end;
}

float AchSkin::Ease(float t, float easeIn, float easeOut, float scale) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    const float m0 = 1 - easeIn / 100, m1 = 1 - easeOut / 100;  // slope at both ends, 1 = linear
    const float eased = t * (m0 + t * ((3 - 2 * m0 - m1) + t * (m0 + m1 - 2)));
    return t + (eased - t) * (scale / 100);
}

// The key in force at frame and how far (0..1, eased) the value has moved to the next one.
const AchSkin::Key* AchSkin::Find(const std::vector<Key>& k, double frame, float* t) {
    *t = 0;
    size_t i = 0;
    for (size_t n = k.size(); n > 1;) {  // last key at or before frame
        const size_t half = n / 2;
        if (k[i + half].frame <= frame) i += half;
        n -= half;
    }
    const Key& a = k[i];
    if (frame > a.frame && i + 1 < k.size() && a.easing != Step) {
        *t = (float)((frame - a.frame) / (k[i + 1].frame - a.frame));
        if (a.easing == Eased) *t = Ease(*t, a.easeIn, a.easeOut, a.easeScale);
    }
    return &a;
}

void AchSkin::Value(const std::vector<Key>& k, double frame, float* v, int n) {
    if (k.empty()) return;
    float t;
    const Key* a = Find(k, frame, &t);
    for (int i = 0; i < n; i++) v[i] = t > 0 ? a->v[i] + (a[1].v[i] - a->v[i]) * t : a->v[i];
}

uint32_t AchSkin::ColourAt(const std::vector<Key>& k, double frame) {
    float t;
    const Key* a = Find(k, frame, &t);
    if (t <= 0) return a->colour;
    uint32_t out = 0;
    for (int s = 0; s < 32; s += 8) {
        const float p = (float)((a->colour >> s) & 255), q = (float)((a[1].colour >> s) & 255);
        out |= (uint32_t)(p + (q - p) * t + 0.5f) << s;
    }
    return out;
}

// ---- layout ----

AchSkin::Matrix AchSkin::Place(const Element& e, const Matrix& up, double frame, float dx, float dy) {
    float pos[2] = {e.x, e.y}, scale[2] = {1, 1}, turn = 0, spin = 0, opacity = 1, show = 1;
    Value(e.keys[Position], frame, pos, 2);
    Value(e.keys[Scale], frame, scale, 2);
    Value(e.keys[Rotation], frame, &spin, 1);
    Value(e.keys[Turn], frame, &turn, 1);
    Value(e.keys[Opacity], frame, &opacity, 1);
    Value(e.keys[Show], frame, &show, 1);
    const float rad = 3.14159265f / 180.0f;
    if (turn != 0) scale[0] *= std::cos(turn * rad);  // about the vertical axis, seen without perspective
    const float cs = spin != 0 ? std::cos(spin * rad) : 1.0f, sn = spin != 0 ? std::sin(spin * rad) : 0.0f;
    const float a = cs * scale[0], b = sn * scale[0], c = -sn * scale[1], d = cs * scale[1];
    const float x = pos[0] + dx + e.pivotX - (a * e.pivotX + c * e.pivotY);
    const float y = pos[1] + dy + e.pivotY - (b * e.pivotX + d * e.pivotY);
    Matrix m = up;  // keeps the parent's clip
    m.a = up.a * a + up.c * b;
    m.b = up.b * a + up.d * b;
    m.c = up.a * c + up.c * d;
    m.d = up.b * c + up.d * d;
    m.x = up.a * x + up.c * y + up.x;
    m.y = up.b * x + up.d * y + up.y;
    m.opacity = up.opacity * opacity;
    m.show = up.show && show >= 0.5f;
    return m;
}

void AchSkin::Emit(const Matrix& m, float x, float y, float w, float h, AchSkinQuad q, std::vector<AchSkinQuad>* out) {
    if (out->size() >= kMaxQuads || !(q.rgba >> 24)) return;
    const float px[4] = {x, x + w, x + w, x}, py[4] = {y, y, y + h, y + h};
    for (int i = 0; i < 4; i++) {
        q.x[i] = m.a * px[i] + m.c * py[i] + m.x;
        q.y[i] = m.b * px[i] + m.d * py[i] + m.y;
        if (!(std::fabs(q.x[i]) < 1e6f && std::fabs(q.y[i]) < 1e6f)) return;  // also NaN
    }
    const float area = (q.x[1] - q.x[0]) * (q.y[3] - q.y[0]) - (q.x[3] - q.x[0]) * (q.y[1] - q.y[0]);
    if (std::fabs(area) < 0.001f) return;  // edge on
    if (m.cut && m.b == 0 && m.c == 0) {
        const float x0 = q.x[0], y0 = q.y[0], kx = (q.u1 - q.u0) / (q.x[1] - x0), ky = (q.v1 - q.v0) / (q.y[3] - y0);
        for (int i = 0; i < 4; i++) {
            q.x[i] = std::max(m.cx0, std::min(m.cx1, q.x[i]));
            q.y[i] = std::max(m.cy0, std::min(m.cy1, q.y[i]));
        }
        if (q.x[0] == q.x[1] || q.y[0] == q.y[3]) return;
        const float u0 = q.u0, v0 = q.v0;
        q.u0 = u0 + (q.x[0] - x0) * kx;
        q.u1 = u0 + (q.x[1] - x0) * kx;
        q.v0 = v0 + (q.y[0] - y0) * ky;
        q.v1 = v0 + (q.y[3] - y0) * ky;
    }
    out->push_back(q);
}

const AchSkin::Glyph* AchSkin::FindGlyph(const Font& f, int cp) {
    const auto less = [](const Glyph& g, int c) { return g.cp < c; };
    const std::vector<Glyph>::const_iterator it = std::lower_bound(f.glyphs.begin(), f.glyphs.end(), cp, less);
    if (it != f.glyphs.end() && it->cp == cp) return &*it;
    return cp == '?' ? nullptr : FindGlyph(f, '?');
}

float AchSkin::Width(const Font& f, const std::string& s) {
    float w = 0;
    for (size_t i = 0; i < s.size();)
        if (const Glyph* g = FindGlyph(f, NextCp(s, &i))) w += g->adv;
    return w;
}

std::string AchSkin::Fit(const Font& f, const std::string& s, float maxW) {
    if (Width(f, s) <= maxW) return s;
    const Glyph* e = FindGlyph(f, 0x2026);
    const std::string dots = e && e->cp == 0x2026 ? "\xE2\x80\xA6" : "...";
    float w = Width(f, dots);
    size_t end = 0;
    for (size_t i = 0; i < s.size();) {
        if (const Glyph* g = FindGlyph(f, NextCp(s, &i))) w += g->adv;
        if (w > maxW) break;
        end = i;
    }
    return s.substr(0, end) + dots;
}

// The lines of a text as they are drawn: wrapped, and cut with dots where they are too wide.
std::vector<std::string> AchSkin::Lines(const Element& e, const AchSkinFields& f) const {
    const Font& font = fonts_[(size_t)e.source];
    const float k = e.size / font.size, maxW = e.w > 0 ? e.w / k + 0.01f : 1e9f;
    const size_t maxLines = std::max((size_t)1, (size_t)(e.h / (font.line * k) + 0.01f));
    const std::string text = Fill(e.text, f);
    std::vector<std::string> lines;
    std::string line;
    for (size_t i = 0; maxLines > 1 && i < text.size();) {  // word wrap; the last line takes the rest and is cut
        size_t end = text.find(' ', i);
        if (end == std::string::npos) end = text.size();
        const std::string joined = (line.empty() ? "" : line + " ") + text.substr(i, end - i);
        if (!line.empty() && Width(font, joined) > maxW) {
            if (lines.size() + 1 == maxLines) {
                line += " " + text.substr(i);
                break;
            }
            lines.push_back(line);
            line = text.substr(i, end - i);
        } else {
            line = joined;
        }
        i = end + 1;
    }
    lines.push_back(maxLines > 1 ? line : text);
    for (std::string& l : lines) l = Fit(font, l, maxW);
    return lines;
}

// The widest line of the texts e follows, rounded up to an even number of screen pixels: parts moved by all or half of it stay sharp.
float AchSkin::FitWidth(const SceneData& c, const Element& e, const AchSkinFields& f, float scale) const {
    float w = 0;
    for (int i : e.fitTo) {
        const Element& text = c.elements[(size_t)i];
        const Font& font = fonts_[(size_t)text.source];
        for (const std::string& l : Lines(text, f)) w = std::max(w, Width(font, l) * text.size / font.size);
    }
    return 2 * std::ceil(w * scale / 2 - 0.01f) / scale;
}

void AchSkin::EmitText(const Element& e, const Matrix& m, uint32_t rgba, const AchSkinFields& f, int row, std::vector<AchSkinQuad>* out) const {
    const Font& font = fonts_[(size_t)e.source];
    const AchSkinPicture& sheet = sheets_[(size_t)font.sheet];
    const float k = e.size / font.size;
    const std::vector<std::string> lines = Lines(e, f);

    const bool upright = m.b == 0 && m.c == 0;
    for (size_t n = 0; n < lines.size(); n++) {
        const std::string& s = lines[n];
        float x = e.align ? (e.w - Width(font, s) * k) * (e.align == 1 ? 0.5f : 1.0f) : 0;
        const float y = (float)n * font.line * k;
        Matrix at = m;
        if (upright) {  // whole pixels, so a font baked at its final size stays sharp
            const float sx = m.a * x + m.x, sy = m.d * y + m.y;
            at.x += std::floor(sx + 0.5f) - sx;
            at.y += std::floor(sy + 0.5f) - sy;
        }
        for (size_t i = 0; i < s.size();) {
            const Glyph* g = FindGlyph(font, NextCp(s, &i));
            if (!g) continue;
            if (g->w > 0 && g->h > 0) {
                AchSkinQuad q;
                q.sheet = font.sheet;
                q.row = row;
                q.rgba = rgba;
                q.u0 = g->x / (float)sheet.w;
                q.v0 = g->y / (float)sheet.h;
                q.u1 = (g->x + g->w) / (float)sheet.w;
                q.v1 = (g->y + g->h) / (float)sheet.h;
                Emit(at, x + g->xo * k, y + g->yo * k, g->w * k, g->h * k, q, out);
            }
            x += g->adv * k;
        }
    }
}

void AchSkin::EmitElement(const Element& e, const Matrix& m, double frame, const AchSkinFields& f, int row, float wider,
                          std::vector<AchSkinQuad>* out) const {
    if (e.kind == Group || !m.show) return;
    const uint32_t c = e.keys[Colour].empty() ? e.colour : ColourAt(e.keys[Colour], frame);
    const uint32_t alpha = (uint32_t)((float)(c >> 24) * std::max(0.0f, std::min(1.0f, m.opacity)) + 0.5f);
    const uint32_t rgba = ((c >> 16) & 255) | (c & 0xFF00) | (c & 255) << 16 | alpha << 24;
    if (!alpha) return;
    if (e.kind == Text) {
        EmitText(e, m, rgba, f, row, out);
        return;
    }
    AchSkinQuad q;
    q.sheet = e.source;
    q.row = row;
    q.rgba = rgba;
    q.u0 = q.v0 = 0;
    q.u1 = q.v1 = 1;
    if (e.source >= 0) {
        const AchSkinPicture& p = sheets_[(size_t)e.source];
        q.u0 = e.sx / (float)p.w;
        q.v0 = e.sy / (float)p.h;
        q.u1 = (e.sx + e.sw) / (float)p.w;
        q.v1 = (e.sy + e.sh) / (float)p.h;
    }
    Emit(m, 0, 0, e.w + wider, e.h, q, out);
}

void AchSkin::Build(Scene s, double seconds, float screenW, float screenH, int position, const AchSkinFields& fields,
                    const AchSkinFields* rows, int rowCount, int selected, std::vector<AchSkinQuad>* out) const {
    const SceneData& c = scenes_[s];
    if (!c.present) return;
    const double frame = FrameAt(s, seconds);
    const float scale = std::min(screenW / c.width, screenH / c.height);
    const float restX = screenW - c.width * scale, restY = screenH - c.height * scale;  // what the uniform scale leaves free
    float offX = 0, offY = 0;
    if (s == Popup) {
        if (position < 0 || position > 8 || !c.anchors[position].set) position = 0;
        offX = c.anchors[position].x;
        offY = c.anchors[position].y;
    }
    std::vector<Matrix> m(c.elements.size());
    const auto one = [&](size_t i, const AchSkinFields& f, bool sel, int row) {
        const Element& e = c.elements[i];
        Matrix root;
        if (e.parent < 0 && e.fill) {
            root.a = screenW / c.width;
            root.d = screenH / c.height;
        } else if (e.parent < 0) {
            const int v = s == List ? e.edgeV : position >= 6 ? 0 : position >= 3 ? 1 : 2;
            const int h = s == List ? e.edgeH : position % 3 == 0 ? 1 : position % 3 == 1 ? 0 : 2;
            root.a = root.d = scale;
            root.x = restX * 0.5f * (float)h + offX * scale;
            root.y = restY * 0.5f * (float)v + offY * scale;
        }
        const float fit = e.fitTo.empty() ? 0 : FitWidth(c, e, f, scale);
        const bool cell = (int)i == c.row && row > 0;
        m[i] = Place(e, e.parent < 0 ? root : m[(size_t)e.parent], frame, e.fitX * fit + (cell ? c.colStep * (float)(row % c.cols) : 0),
                     cell ? c.rowStep * (float)(row / c.cols) : 0);
        if (e.when && !(e.when & (f.state | (sel ? kSelected : 0)))) m[i].show = false;
        Matrix& g = m[i];
        if (e.clip && g.b == 0 && g.c == 0) {
            const float x = g.a * (e.w + e.fitW * fit) + g.x, y = g.d * e.h + g.y;
            g.cx0 = std::max(std::min(g.x, x), g.cut ? g.cx0 : -1e6f);
            g.cx1 = std::max(g.cx0, std::min(std::max(g.x, x), g.cut ? g.cx1 : 1e6f));
            g.cy0 = std::max(std::min(g.y, y), g.cut ? g.cy0 : -1e6f);
            g.cy1 = std::max(g.cy0, std::min(std::max(g.y, y), g.cut ? g.cy1 : 1e6f));
            g.cut = true;
        }
        const size_t before = out->size();
        EmitElement(e, g, frame, f, row, e.fitW * fit, out);
        // Grid: the white stand-in trophy vanishes on the light panel unless the selection mark is behind it, so it is inked green there.
        const unsigned states = AchSkinFields::Normal | AchSkinFields::Locked | AchSkinFields::Secret | AchSkinFields::NoPicture;
        if (!sel && row >= 0 && c.cols > 1 && e.kind != Text && (e.when & states) == AchSkinFields::NoPicture)
            for (size_t q = before; q < out->size(); q++)
                if (((*out)[q].rgba & 0xFFFFFFu) == 0xFFFFFFu) (*out)[q].rgba &= 0xFF107C10u;  // a colour the skin chose stays
    };
    for (size_t i = 0; i < c.elements.size(); i++) {
        if (!c.elements[i].inRow) {
            one(i, fields, (fields.state & (AchSkinFields::Normal | AchSkinFields::Locked | AchSkinFields::Secret)) != 0, -1);
        } else if ((int)i == c.row) {  // every row whole, at the template's place in the drawing order
            for (int r = 0; r < std::min(rowCount, c.rows * c.cols); r++)
                for (size_t j = i; j < c.elements.size(); j++)
                    if (c.elements[j].inRow) one(j, rows[r], r == selected, r);
        }
    }
}

bool AchSkin::Bounds(const std::vector<AchSkinQuad>& all, float* x, float* y, float* w, float* h) {
    *x = *y = *w = *h = 0;
    if (all.empty()) return false;
    float x0 = all[0].x[0], x1 = x0, y0 = all[0].y[0], y1 = y0;
    for (const AchSkinQuad& q : all)
        for (int i = 0; i < 4; i++) {
            x0 = std::min(x0, q.x[i]);
            x1 = std::max(x1, q.x[i]);
            y0 = std::min(y0, q.y[i]);
            y1 = std::max(y1, q.y[i]);
        }
    *x = x0;
    *y = y0;
    *w = x1 - x0;
    *h = y1 - y0;
    return true;
}

}  // namespace xna
