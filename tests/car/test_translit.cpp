// Checks nbt::toIso (translit_iso.hpp). Build on the PC or in the VM: c++ -Isrc/car tests/car/test_translit.cpp -o test_translit && ./test_translit
#include "translit_iso.hpp"
#include <stdio.h>
static int bad = 0;
static void eq(const char* in, const char* want) {
    const std::string got = nbt::toIso(in);
    if (got != want) { ++bad; printf("FAIL: '%s' -> '%s' (want '%s')\n", in, got.c_str(), want); }
}
int main() {
    eq("Hauptstra\xC3\x9F" "e", "Hauptstra\xDF" "e");                          // ss, Latin-1 direct
    eq("M\xC3\xBCnchen", "M\xFC" "nchen");
    eq("\xE2\x82\xAC", "\xA4");                                                // euro
    eq("\xC5\xA0" "umava", "\xA6" "umava");                                    // S caron has its own code
    eq("\xC5\x81\xC3\xB3" "d\xC5\xBA", "Lodz");                                // Lodz: L-stroke, o acute (Latin-1 o acute stays)
    eq("\xC4\x8C" "esk\xC3\xA1", "Cesk\xE1");                                  // C caron, a acute stays
    eq("\xC3\x90" "o", "\xD0" "o");
    eq("\xD0\xA2\xD0\xB2\xD0\xB5\xD1\x80\xD1\x81\xD0\xBA\xD0\xB0\xD1\x8F", "Tverskaya");
    eq("\xD0\xA2\xD0\xB2\xD0\xB5\xD1\x80\xD1\x81\xD0\xBA\xD0\xB0\xD1\x8F \xD1\x83\xD0\xBB\xD0\xB8\xD1\x86\xD0\xB0", "Tverskaya ulitsa");
    eq("\xD0\xA9\xD0\xB5\xD0\xBB\xD0\xBA\xD0\xBE\xD0\xB2\xD0\xBE", "Shchelkovo");
    eq("\xCE\x91\xCE\xB8\xCE\xB7\xCE\xBD\xCF\x8E\xCE\xBD", "Athinon");           // Athinon (Greek)
    eq("\xE4\xB8\xAD", "?");                                                   // CJK stays '?'
    eq("a\xC2\xBD", "a?");                                                     // 1/2 has no ISO-8859-15 code
    printf(bad ? "%d failed\n" : "all passed\n", bad);
    return bad != 0;
}
