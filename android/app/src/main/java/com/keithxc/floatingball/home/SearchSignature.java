package com.keithxc.floatingball.home;

/**
 * Lossy candidate filter for substrings/prefixes, never a query-result cache. A real match must
 * contain all query characters and adjacent pairs in some searchable field. Hash collisions only
 * admit extra candidates; AppIndex still computes the exact score and stable result order.
 * Ignore spaces in both fields and query because phonetic keys also accept compact queries.
 */
final class SearchSignature {
    private final long characters, pairsLow, pairsHigh;

    private SearchSignature(long characters, long pairsLow, long pairsHigh) {
        this.characters = characters;
        this.pairsLow = pairsLow;
        this.pairsHigh = pairsHigh;
    }

    static SearchSignature of(String... fields) {
        long characters = 0, low = 0, high = 0;
        for (String field : fields) {
            int previous = -1;
            for (int i = 0; i < field.length(); i++) {
                char c = field.charAt(i);
                if (c == ' ') continue;
                characters |= 1L << (mix(c) & 63);
                if (previous >= 0) {
                    int pair = mix((previous << 16) | c);
                    if ((pair & 64) == 0) low |= 1L << (pair & 63);
                    else high |= 1L << (pair & 63);
                }
                previous = c;
            }
        }
        return new SearchSignature(characters, low, high);
    }

    boolean mayContain(SearchSignature query) {
        return (characters & query.characters) == query.characters
            && (pairsLow & query.pairsLow) == query.pairsLow
            && (pairsHigh & query.pairsHigh) == query.pairsHigh;
    }

    private static int mix(int value) {
        value = (value ^ (value >>> 16)) * 0x7feb352d;
        value = (value ^ (value >>> 15)) * 0x846ca68b;
        return value ^ (value >>> 16);
    }
}
