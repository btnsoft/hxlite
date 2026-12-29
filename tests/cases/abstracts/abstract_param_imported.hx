import haxe.ds.Option;
abstract Value(haxe.ds.Option<Int>) from haxe.ds.Option<Int> {
    @:from static function ofString(s:String):Value return haxe.ds.Option.None;
}
class Main {
    static function read(value:Value) return switch value {
        case Some(n): n;
        case None: 0;
    }
    static function main() {
        Sys.println(read(haxe.ds.Option.Some(42)));
        Sys.println(read("none"));
    }
}
