import haxe.io.Bytes;
import haxe.zip.Compress;
import haxe.zip.Uncompress;
class Main {
    static function main() {
        for (level in [0, 1, 6, 9]) {
            for (b in [Bytes.ofString("abcabcabcabcdabc"), Bytes.ofHex("00017f80fffe0000"), Bytes.ofString("İstanbul 🌍")]) {
                var compressed = Compress.run(b, level);
                if (Uncompress.run(compressed).compare(b) != 0) throw "round trip failed";
            }
            Sys.println(level);
        }
    }
}
