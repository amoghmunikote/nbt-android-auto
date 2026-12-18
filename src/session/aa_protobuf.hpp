// aa_protobuf.hpp: minimal protobuf reader for the Android Auto status channels (no generated code on the head unit).
// Header only; used by aa_nav_status.cpp and aa_media_status.cpp.
#ifndef AA_PROTOBUF_HPP
#define AA_PROTOBUF_HPP

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace aa_pb {

// one varint at p (advances p); false if it runs past e
inline bool varint(const uint8_t*& p, const uint8_t* e, unsigned long long& v)
{
    v = 0;
    for (int sh = 0; p < e && sh < 64; sh += 7) {
        uint8_t b = *p++;
        v |= (unsigned long long)(b & 0x7f) << sh;
        if (!(b & 0x80))
            return true;
    }
    return false;
}

// First occurrence of field num in a message: varint -> *v, length-delimited -> *d / *n.
// Returns the wire type (0 or 2) or -1 if the field is missing or the message is malformed.
inline int field(const uint8_t* p, size_t len, unsigned num, unsigned long long* v, const uint8_t** d, size_t* n)
{
    const uint8_t* e = p + len;
    while (p < e) {
        unsigned long long tag, x;
        if (!varint(p, e, tag))
            return -1;
        unsigned w = (unsigned)(tag & 7), f = (unsigned)(tag >> 3); // wire type, field number
        if (w == 0) { // varint
            if (!varint(p, e, x))
                return -1;
            if (f == num) {
                if (v)
                    *v = x;
                return 0;
            }
        } else if (w == 2) { // length-delimited
            if (!varint(p, e, x) || x > (unsigned long long)(e - p))
                return -1;
            if (f == num) {
                if (d)
                    *d = p;
                if (n)
                    *n = (size_t)x;
                return 2;
            }
            p += x;
        } else if (w == 1) { // 64 bit
            if (e - p < 8)
                return -1;
            p += 8;
        } else if (w == 5) { // 32 bit
            if (e - p < 4)
                return -1;
            p += 4;
        } else
            return -1;
    }
    return -1;
}

// sub-message (or bytes) field num
inline bool sub(const uint8_t* p, size_t len, unsigned num, const uint8_t** d, size_t* n)
{
    return field(p, len, num, 0, d, n) == 2;
}

// k-th (0-based) length-delimited occurrence of field num (repeated sub-messages such as NavigationState.steps)
inline bool sub_nth(const uint8_t* p, size_t len, unsigned num, unsigned k, const uint8_t** d, size_t* n)
{
    const uint8_t* e = p + len;
    while (p < e) {
        unsigned long long tag, x;
        if (!varint(p, e, tag))
            return false;
        unsigned w = (unsigned)(tag & 7), f = (unsigned)(tag >> 3);
        if (w == 0) {
            if (!varint(p, e, x))
                return false;
        } else if (w == 2) {
            if (!varint(p, e, x) || x > (unsigned long long)(e - p))
                return false;
            if (f == num) {
                if (!k) {
                    *d = p;
                    *n = (size_t)x;
                    return true;
                }
                --k;
            }
            p += x;
        } else if (w == 1) {
            if (e - p < 8)
                return false;
            p += 8;
        } else if (w == 5) {
            if (e - p < 4)
                return false;
            p += 4;
        } else
            return false;
    }
    return false;
}

// integer field num
inline bool integer(const uint8_t* p, size_t len, unsigned num, long long* v)
{
    unsigned long long x;
    if (field(p, len, num, &x, 0, 0) != 0)
        return false;
    *v = (long long)x;
    return true;
}

// string field num, control characters replaced by spaces ("" if missing)
inline std::string str(const uint8_t* p, size_t len, unsigned num)
{
    const uint8_t* d;
    size_t n;
    if (field(p, len, num, 0, &d, &n) != 2)
        return std::string();
    std::string s((const char*)d, n);
    for (size_t i = 0; i < s.size(); ++i)
        if ((unsigned char)s[i] < 0x20)
            s[i] = ' ';
    return s;
}

} // namespace aa_pb

#endif
