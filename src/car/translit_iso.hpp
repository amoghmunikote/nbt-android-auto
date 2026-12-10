// UTF-8 -> ISO-8859-15 for the instrument cluster / HUD text (HUDTerminal 210, coding 01), used by nbt_cluster.
// Latin-1 letters pass through (except where ISO-8859-15 differs), Latin Extended-A letters lose their marks (l-stroke,
// caron, ogonek...), Cyrillic and Greek are transliterated (Russian, Ukrainian, Bulgarian, Serbian, Greek street names),
// the euro sign, S/s/Z/z with caron, OE/oe and Y with diaeresis keep their ISO-8859-15 codes; everything else is '?'.
// 2026-12-02, checked on the PC only (tests/car/test_translit.cpp), not car-tested.
#ifndef NBT_TRANSLIT_ISO_HPP
#define NBT_TRANSLIT_ISO_HPP
#include <string>
namespace nbt {
namespace translit {
static const char* const kCyr[] = {  // U+0400..U+04BF (0 = no mapping)
0, "Yo", "Dj", "G", "Ye", "Dz", "I", "Yi",
"J", "Lj", "Nj", "C", "K", 0, "U", "Dz",
"A", "B", "V", "G", "D", "E", "Zh", "Z",
"I", "Y", "K", "L", "M", "N", "O", "P",
"R", "S", "T", "U", "F", "Kh", "Ts", "Ch",
"Sh", "Shch", "", "Y", "", "E", "Yu", "Ya",
"a", "b", "v", "g", "d", "e", "zh", "z",
"i", "y", "k", "l", "m", "n", "o", "p",
"r", "s", "t", "u", "f", "kh", "ts", "ch",
"sh", "shch", "", "y", "", "e", "yu", "ya",
0, "yo", "dj", "g", "ye", "dz", "i", "yi",
"j", "lj", "nj", "c", "k", 0, "u", "dz",
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
"G", "g", 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
0, 0, 0, 0, 0, 0, 0, 0,
};
static const char* const kGreek[] = {  // U+0380..U+03CF (0 = no mapping)
0, 0, 0, 0, 0, 0, "A", 0,
"E", "I", "I", 0, "O", 0, "Y", "O",
"i", "A", "V", "G", "D", "E", "Z", "I",
"Th", "I", "K", "L", "M", "N", "X", "O",
"P", "R", 0, "S", "T", "Y", "F", "Ch",
"Ps", "O", "I", "Y", "a", "e", "i", "i",
"y", "a", "v", "g", "d", "e", "z", "i",
"th", "i", "k", "l", "m", "n", "x", "o",
"p", "r", "s", "s", "t", "y", "f", "ch",
"ps", "o", "i", "y", "o", "y", "o", 0,
};
static const char kExtA[] =  // U+0100..U+017F: base letter; '.' = ISO-8859-15 has the letter itself (handled in append)
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGg"
    "GgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOoOo..RrRrRrSsSsSs"
    "..TtTtTtUuUuUuUuUuUuWwYy.ZzZz..s";

inline void append(std::string& o, unsigned cp) {
    if (cp < 0x80) { o += (char)cp; return; }
    switch (cp) {                                   // ISO-8859-15 differs from Latin-1 here
        case 0x20AC: o += (char)0xA4; return;       // euro
        case 0x160: o += (char)0xA6; return;  case 0x161: o += (char)0xA8; return;   // S / s caron
        case 0x17D: o += (char)0xB4; return;  case 0x17E: o += (char)0xB8; return;   // Z / z caron
        case 0x152: o += (char)0xBC; return;  case 0x153: o += (char)0xBD; return;   // OE / oe
        case 0x178: o += (char)0xBE; return;                                         // Y diaeresis
        case 0xA4: case 0xA6: case 0xA8: case 0xB4: case 0xB8: case 0xBC: case 0xBD: case 0xBE: o += '?'; return;
        default: break;
    }
    if (cp >= 0xA0 && cp <= 0xFF) { o += (char)cp; return; }
    const char* t = 0;
    if (cp >= 0x100 && cp <= 0x17F) {
        o += kExtA[cp - 0x100];
        if (cp == 0x132) o += 'J';                   // IJ
        if (cp == 0x133) o += 'j';
        return;
    }
    if (cp >= 0x400 && cp < 0x4C0) t = kCyr[cp - 0x400];
    else if (cp >= 0x380 && cp < 0x3D0) t = kGreek[cp - 0x380];
    if (t) o += t;                                   // may be empty (Cyrillic hard / soft sign)
    else o += '?';
}
}  // namespace translit

inline std::string toIso(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { o += (char)c; ++i; continue; }
        unsigned cp = 0; size_t n = 0;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; } else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; } else { ++i; continue; }
        if (i + n > s.size()) break;
        for (size_t k = 1; k < n; ++k) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        i += n;
        translit::append(o, cp);
    }
    return o;
}
}  // namespace nbt
#endif
