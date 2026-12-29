/* Default embedded-library contracts, independent of external class paths. */
#include "libhxl.h"
#include "check.h"

static void text_result(HxlVM *vm, const char *name, const char *expected) {
    HxlValue value;
    bool ok = hxl_call(vm, name, 0, NULL, &value);
    if (!ok) fprintf(stderr, "%s: %s\n", name, hxl_error(vm));
    CHECK(ok && value.kind == HXL_STRING && value.as.string.length == strlen(expected)
        && !memcmp(value.as.string.bytes, expected, strlen(expected)));
}

int main(void) {
    static const char source[] =
        "import haxe.crypto.Sha224;\n"
        "import haxe.crypto.Sha256;\n"
        "import haxe.io.Bytes;\n"
        "class Main {\n"
        "  public static function grow() {\n"
        "    var a = [5, 6, 7]; a.shift(); a.shift(); a.resize(3);\n"
        "    return Std.string(a);\n"
        "  }\n"
        "  public static function objects() {\n"
        "    var a = [{i:1},{i:2},{i:3}]; a.shift(); a.shift(); a.resize(4);\n"
        "    if (a[0].i != 3 || a[1] != null || a[2] != null || a[3] != null) return 'shift';\n"
        "    a.resize(0); a.resize(40);\n"
        "    for (v in a) if (v != null) return 'resize';\n"
        "    return 'ok';\n"
        "  }\n"
        "  public static function utf224() return Sha224.encode('\xC3\xA9');\n"
        "  public static function utf256() return Sha256.encode('\xC3\xA9');\n"
        "  public static function binary224() return Sha224.make(Bytes.ofHex('80')).toHex();\n"
        "  static function main() {}\n"
        "}\n";
    HxlVM *vm = hxl_new();
    CHECK(vm != NULL);
    if (!vm) return CHECK_DONE();
    bool ok = hxl_compile(vm, "Main.hx", source, sizeof source - 1);
    if (!ok) fprintf(stderr, "%s\n", hxl_error(vm));
    CHECK(ok);
    if (ok) {
        text_result(vm, "Main.grow", "[7,null,null]");
        text_result(vm, "Main.objects", "ok");
        /* Independently checked against hashlib for UTF-8 C3 A9 and raw 80. */
        text_result(vm, "Main.utf224", "33dd9448e5538d16ddc6df32dd7f16240cac6cb5238c1c22cb33ae66");
        text_result(vm, "Main.utf256", "4a99557e4033c3539de2eb65472017cad5f9557f7a0625a09f1c3f6e2ba69c4c");
        text_result(vm, "Main.binary224", "c59633bc479e7da3318d9f603afb1c494195e5e11630cac0e36d3758");
    }
    hxl_free(vm);
    return CHECK_DONE();
}
