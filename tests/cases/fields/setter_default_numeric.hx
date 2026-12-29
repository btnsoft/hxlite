class Main {
    static var scale(default, set):Float;
    static function set_scale(v = 1) return scale = v;
    static var count(default, set):Int;
    static function set_count(v:Float = 3.5):Int return count = Std.int(v);
    static function main() {
        Sys.println(set_scale());
        Sys.println(set_scale(2.5));
        Sys.println(set_count());
        Sys.println(set_count(4.5));
    }
}
