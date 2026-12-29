class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        var alloc:Dynamic = haxe.io.Bytes.alloc;
        show(() -> alloc("a").length);
        show(() -> alloc(1.5).length);
        show(() -> alloc(true).length);
        show(() -> alloc([1]).length);
    }
}
