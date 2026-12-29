class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        var time:Dynamic = Date.fromTime(0).getTime;
        show(() -> time(1));
        show(() -> time());
    }
}
