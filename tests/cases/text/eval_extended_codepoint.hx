class Main {
    static function main() {
        for (v in [0x7f, 0x80, 0xffff, 0x10000, 0x10ffff, 0x110000, 0x1fffff, 0x200000, 0x3ffffff, 0x4000000, 0x7fffffff]) {
            var s = String.fromCharCode(v);
            var b = new StringBuf();
            b.addChar(v);
            trace(s.length, s.charCodeAt(0), b.toString() == s, s.split("").length, haxe.io.Bytes.ofString(s).toHex());
        }
    }
}
