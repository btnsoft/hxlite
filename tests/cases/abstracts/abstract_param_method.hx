abstract Box<T>(T) {
    @:from static function box<X>(x:X):Box<X> return cast x;
}
class Main {
    static function item():Box<haxe.ds.Option<Int>> return Some(42);
    static function empty():Box<haxe.ds.Option<Int>> return None;
    static function main() {
        Sys.println(item());
        Sys.println(empty());
    }
}
