abstract Value(haxe.ds.Option<Int>) from haxe.ds.Option<Int> {
    @:from static function parse(s:String):Value return Some(s.length);
}
class Main {
    static function main() {
        var value:Value = "ok";
        Sys.println(value);
    }
}
