import eval.NativeString;
import haxe.io.Bytes;

class Main {
    static function main() {
        var a:Dynamic = NativeString.fromString("abc");
        var b:Dynamic = NativeString.fromBytes(Bytes.ofHex("616263"));
        Sys.println(Type.typeof(a));
        Sys.println(Type.getClass(a));
        Sys.println([a == b, a == "abc", a == Bytes.ofString("abc")]);
        Sys.println(a.length);
        Sys.println([a, b]);
        var first = NativeString.fromBytes(Bytes.ofHex("80"));
        Sys.println([first.toString().length, Std.string(first).length]);
    }
}
