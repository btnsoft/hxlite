import haxe.io.Bytes;

class Main {
    static function main() {
        for (hex in ["4180", "c328", "c34142", "c3a980", "80c3a9", "c3a9ff", "e2414243", "f09f"]) {
            var b = Bytes.ofHex(hex);
            var s = b.getString(0, b.length);
            Sys.println(Bytes.ofString(s).toHex() + " " + s.length);
        }
    }
}
