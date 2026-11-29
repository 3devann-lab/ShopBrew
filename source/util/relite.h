#pragma once
#include <stdbool.h>

// Small backtracking regex engine (ECMAScript-ish subset): literals, . [] [^] ranges,
// \d \w \s and their negations, escapes, * + ? {n,m} (greedy and lazy), ( | ), ^ $.
// Returns false if the pattern is invalid or doesn't match.
bool re_search(const char* pattern, const char* text, int* match_start, int* match_end);
bool re_full_match(const char* pattern, const char* text);
