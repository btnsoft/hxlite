import haxe.io.Bytes;
import haxe.zip.Uncompress;

class Main {
    static function main() {
        // Haxe 4.3.7 and hxlite encode the same input differently at level 6.
        for (hex in ["789c4b4c4a4e84a114200600341e0623", "789c4b4c4a86a314200600341e0623"])
            Sys.println(Uncompress.run(Bytes.ofHex(hex)).toString());
    }
}
