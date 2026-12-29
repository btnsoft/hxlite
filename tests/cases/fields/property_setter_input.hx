class Base<T> {
    public var value(default,set):T;
    public function new() {}
    function set_value(v:Dynamic):T {
        Sys.println(v);
        return value;
    }
}
class Derived extends Base<Int> {}
abstract Size(Int) {
    public function new() this = 0;
    public var width(get,set):Int;
    function get_width() return this;
    function set_width(v:Float):Int return Std.int(v);
}
class Main {
    public static var count(default,set):Int;
    static function set_count(v:Float):Int return count = Std.int(v);
    static function main() {
        new Derived().value = "input";
        var w:Int = new Size().width = 3.5;
        Sys.println(w);
        Sys.println(count = 4.5);
        count += 2;
        Sys.println(count);
    }
}
