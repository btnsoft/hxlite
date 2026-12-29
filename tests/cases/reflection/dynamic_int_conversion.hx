class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        var random:Dynamic = Std.random;
        var part:Dynamic = "hello".substr;
        var byteAt:Dynamic = haxe.io.Bytes.ofString("a").get;
        var add:Dynamic = new haxe.io.BytesBuffer().addByte;
        show(() -> random("a"));
        show(() -> part(0,1.5));
        show(() -> byteAt("a"));
        show(() -> add("a"));
        show(() -> part(1.5,2));
        show(() -> byteAt(0.5));
    }
}
