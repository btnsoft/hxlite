class Target {
    public var item:Int;
    public function new() {}
    public inline function skip(a:Int, b:Int):Void {}
    public inline function keep(a:Int):Void Sys.println(a);
}
class Main {
    static var calls = 0;
    static function next():Int return ++calls;
    static function main() {
        var out = new Target();
        var missing:Target = null;
        try out.skip(missing.item, next()) catch (_:Dynamic) Sys.println(calls);
        try out.skip(next(), missing.item) catch (_:Dynamic) Sys.println(calls);
        out.skip(missing.item, 0);
        out.keep(next());
    }
}
