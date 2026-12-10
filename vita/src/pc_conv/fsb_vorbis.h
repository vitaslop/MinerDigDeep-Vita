// FSB5 (FMOD Vorbis, as stored by Unity AudioClips) -> standalone .ogg. C++ port of vita/tools/convert/fsb_vorbis.py.
// Output is byte-identical to the Python version (= AssetRipper/Fmod5Sharp). 32-bit safe; one clip in memory at a time,
// pages are streamed to a caller sink; the player DLL is scanned in 1 MB chunks.
#ifndef PC_CONV_FSB_VORBIS_H
#define PC_CONV_FSB_VORBIS_H

#include <stddef.h>
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace fsbv {

// Receives the ogg bytes in order (one call per page). Return false to abort.
class OggSink {
public:
    virtual ~OggSink() {}
    virtual bool Write(const uint8_t* data, size_t n) = 0;
};

// Convenience sink collecting everything in memory.
class VectorSink : public OggSink {
public:
    virtual bool Write(const uint8_t* d, size_t n) { buf.insert(buf.end(), d, d + n); return true; }
    std::vector<uint8_t> buf;
};

typedef std::map<uint32_t, std::vector<uint8_t> > SetupMap;  // setup-header CRC32 -> "\x05vorbis..." packet

// CRC32 of the clip's Vorbis setup header (FSB5 chunk type 11). false + err if not a single-sample Vorbis FSB5.
bool Fsb5SetupCrc(const uint8_t* fsb, size_t n, uint32_t* crc, std::string* err);

// Scan `dll_path` (UnityPlayer.dll) for the setup headers whose CRC32 is in `crcs`; missing ones are simply absent.
bool FindSetupHeaders(const std::string& dll_path, const std::vector<uint32_t>& crcs, SetupMap* out, std::string* err);

// Convert one FSB5 clip; streams the ogg to `sink`. Fails (err) if its setup header is not in `setup`.
bool Fsb5ToOgg(const uint8_t* fsb, size_t n, const SetupMap& setup, OggSink* sink, std::string* err);

}  // namespace fsbv

#endif
