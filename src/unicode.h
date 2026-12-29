/* Character properties used by strings and regular expressions. The tables are in unicode.c, which
 * tools/GenUnicode.hx makes from Unicode 14. */
#ifndef HXL_UNICODE_H
#define HXL_UNICODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ORDER CAT: general categories. The generated tables hold these numbers, and code asks for whole
 * groups with <= and >=, so the order is fixed. */
enum {
    CAT_LU, CAT_LL, CAT_LT, CAT_LM, CAT_LO,                     /* letters */
    CAT_MN, CAT_MC, CAT_ME,                                     /* marks */
    CAT_ND, CAT_NL, CAT_NO,                                     /* numbers */
    CAT_PC, CAT_PD, CAT_PS, CAT_PE, CAT_PI, CAT_PF, CAT_PO,     /* punctuation */
    CAT_SM, CAT_SC, CAT_SK, CAT_SO,                             /* symbols */
    CAT_ZS, CAT_ZL, CAT_ZP,                                     /* separators */
    CAT_CC, CAT_CF, CAT_CS, CAT_CO, CAT_CN                      /* control, format and the rest */
};

int uni_cat(uint32_t c);
uint32_t uni_upper(uint32_t c);
uint32_t uni_lower(uint32_t c);
/* The next character that only differs in case; following it returns to the start. */
uint32_t uni_next_case(uint32_t c);
/* The number of a script for uni_in_script, negative when there is none of this name. */
int uni_script(const char *name, size_t len);
bool uni_in_script(uint32_t c, int script);

#endif
