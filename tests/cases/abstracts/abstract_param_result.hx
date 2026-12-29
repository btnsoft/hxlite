abstract Group<T>(haxe.ds.Option<Int>) from haxe.ds.Option<Int> {
    @:from static function fromString(s:String):Group<String> return haxe.ds.Option.None;
}
class Main {
    static function item():Group<Int> return Some(42);
    static function main() Sys.println(item());
}
