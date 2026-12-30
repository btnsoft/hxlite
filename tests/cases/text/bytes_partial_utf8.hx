import haxe.io.Bytes;

class Main {
    static function main() {
        var b = Bytes.ofString("À€😀");
        for (i in 0...b.length) {
            var s = b.getString(i, 1);
            Sys.println(Bytes.ofString(s).toHex() + " " + s.length);
        }
        for (n in 0...5) {
            var s = b.getString(5, n);
            Sys.println(Bytes.ofString(s).toHex() + " " + s.length);
        }
        try Sys.println(b.sub(0, 1).toString()) catch (e:Dynamic) Sys.println(e);
    }
}
