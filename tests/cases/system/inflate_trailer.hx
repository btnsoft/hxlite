import haxe.io.*;
import haxe.zip.InflateImpl;
class Main {
    static function main() {
        for (s in ["789c4b040000620062", "789c4b040000620063", "789c4b040001620062"]) {
            var src = new BytesInput(Bytes.ofHex(s));
            try Sys.println(InflateImpl.run(src, 1).toString()) catch (e:haxe.Exception) Sys.println(e.message);
        }
        var stream = new InflateImpl(new BytesInput(Bytes.ofHex("4b0400")), false, false);
        var b = Bytes.alloc(4);
        Sys.println(stream.readBytes(b, 0, 4) + ":" + b.get(0));
    }
}
