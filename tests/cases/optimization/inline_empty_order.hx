class Box {
    public function new() {}
    public inline function skip(left:Int, right:Int):Void {}
}
class Main {
    static var log = "";
    static function receiver():Box {
        log += "r";
        return null;
    }
    static function value(n:Int):Int {
        log += Std.string(n);
        return n;
    }
    static function fail():Int throw "failed";
    static function main() {
        receiver().skip(value(1), value(2));
        try receiver().skip(fail(), value(3)) catch (e:Dynamic) log += Std.string(e);
        Sys.println(log);
    }
}
