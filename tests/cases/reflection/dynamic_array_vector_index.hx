class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        show(() -> {var v = new haxe.ds.Vector<Int>(2); v[-1] = 9; 1;});
        show(() -> {var a = [1,2]; a[-1] = 9; 1;});
    }
}
