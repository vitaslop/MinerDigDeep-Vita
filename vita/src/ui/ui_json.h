// Minimal JSON reader for the pack's sprites.json / ui.json (objects, arrays, strings, numbers, true/false/null).
#pragma once
#include <string>
#include <vector>
#include <utility>

namespace mdd_ui {

struct JVal {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    double num = 0;
    bool b = false;
    std::string str;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal> > obj;
    const JVal* get(const char* key) const;   // null if absent / not an object
    double n(const char* key, double def = 0) const { const JVal* v = get(key); return v && v->type == NUM ? v->num : def; }
    std::string s(const char* key) const { const JVal* v = get(key); return v && v->type == STR ? v->str : std::string(); }
};
bool json_parse(const std::string& text, JVal* out, std::string* err);
bool json_load(const std::string& path, JVal* out, std::string* err);

} // namespace mdd_ui
