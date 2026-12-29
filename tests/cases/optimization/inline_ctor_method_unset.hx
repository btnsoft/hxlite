class Cell {
    public var n:Int;
    public function new() {}
    public inline function get() return n;
}
class Main {
    @:haxe.warning("-WConstructorInliningCancelled")
    static function main() {
        var a = inline new Cell();
        Sys.println(a.get());
    }
}
