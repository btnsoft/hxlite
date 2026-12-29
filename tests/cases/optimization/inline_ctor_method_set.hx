class Cell {
    public var n:Int;
    public function new() {}
    public inline function put(v:Int) n = v;
    public inline function get() return n;
}
class Main {
    static function main() {
        var a = inline new Cell();
        var b = a;
        b.put(40);
        Sys.println(a.get() + 2);
        Sys.println(a.n);
    }
}
