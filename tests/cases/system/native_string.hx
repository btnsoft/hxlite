import eval.NativeString;
import haxe.io.Bytes;

class Main {
    static function main() {
        var s:NativeString = "Aé😀";
        var b = Bytes.ofHex("610062");
        var t:NativeString = b;
        b.set(0, 90);
        Sys.println([s.length, s.code(1), s.code(2)]);
        Sys.println(Bytes.ofString(s.char(1)).toHex());
        Sys.println(s.sub(1, 2).toString());
        Sys.println(s.sub(3, 100).toBytes().toHex());
        Sys.println((t + s).toBytes().toHex());
        var copy = t.toBytes();
        copy.set(0, 90);
        Sys.println(t.toBytes().toHex());
        Sys.println(t == NativeString.fromString("a\x00b"));
        Sys.println(Std.string(s));
        for (f in [() -> s.char(-1), () -> Std.string(s.code(7)), () -> s.sub(8).toString(), () -> s.sub(0, -1).toString()])
            try Sys.println(f()) catch (e:Dynamic) Sys.println(e);
    }
}
