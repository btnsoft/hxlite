extern class C {
    public inline function value(x:Int, extra = 4):Int return x+extra;
}
typedef Readable = { function value(x:Int):Int; }
@:multiType abstract Wrap(Readable) {
    public function new();
    @:to extern inline function concrete():C return null;
    public inline function get(x:Int) return this.value(x);
}
class Main {
    static var n = 0;
    static function make() { n++; return new Wrap(); }
    static function main() {
        var r = make().get(++n);
        Sys.println(r + ":" + n);
    }
}
