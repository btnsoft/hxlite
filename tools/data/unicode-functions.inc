int uni_cat(uint32_t c) {
    size_t lo = 0, hi = sizeof cats / sizeof *cats;
    while (hi - lo > 1) {
        size_t mid = (lo + hi) / 2;
        if (cats[mid] >> 5 <= c) lo = mid;
        else hi = mid;
    }
    return (int)(cats[lo] & 31);
}

static uint32_t mapped(const CaseRun *t, size_t n, uint32_t c) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (t[mid].hi < c) lo = mid + 1;
        else hi = mid;
    }
    if (lo < n && c >= t[lo].lo && (c - t[lo].lo) % (uint32_t)t[lo].step == 0) return (uint32_t)((int64_t)c + t[lo].delta);
    return c;
}
uint32_t uni_upper(uint32_t c) { return mapped(upper_runs, sizeof upper_runs / sizeof *upper_runs, c); }
uint32_t uni_lower(uint32_t c) { return mapped(lower_runs, sizeof lower_runs / sizeof *lower_runs, c); }
uint32_t uni_next_case(uint32_t c) { return mapped(cycle_runs, sizeof cycle_runs / sizeof *cycle_runs, c); }

int uni_script(const char *name, size_t len) {
    for (size_t i = 0; i < sizeof script_names / sizeof *script_names; i++)
        if (strlen(script_names[i]) == len && !memcmp(script_names[i], name, len)) return (int)i;
    return -1;
}
bool uni_in_script(uint32_t c, int script) {
    for (size_t i = 0; i < sizeof scripts / sizeof *scripts; i++)
        if ((int)scripts[i].script == script && c >= scripts[i].lo && c <= scripts[i].hi) return true;
    return false;
}
