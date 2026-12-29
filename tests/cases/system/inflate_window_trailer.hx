import haxe.io.*;
import haxe.zip.*;
class Main {
    static function main() {
        var raw = Bytes.alloc(81000);
        for (i in 0...raw.length) raw.set(i, (i + 51) & 255);
        var packed = Compress.run(raw, 6);
        Sys.println(InflateImpl.run(new BytesInput(packed), 257).compare(raw));
        packed.set(packed.length-1, packed.get(packed.length-1) ^ 1);
        try InflateImpl.run(new BytesInput(packed), 257) catch (e:haxe.Exception) Sys.println(e.message);
    }
}
