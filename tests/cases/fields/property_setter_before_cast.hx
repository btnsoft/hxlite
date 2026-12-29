abstract Wrapped(String) from String {
    @:from public static function convert(i:Int):Wrapped return Std.string(i + 10);
}
class Main {
    static var name(get,set):Wrapped;
    static function get_name():Wrapped return "name";
    static function set_name(v:Any):Wrapped {
        Sys.println(v);
        return "result";
    }
    static function main() {
        var w:Wrapped = 20;
        Sys.println(w);
        Sys.println(name = 20);
    }
}
