class Point {
    public var x:Int;
    public var y:Int;
    public extern inline function new(n:Int) x = n;
}
class Main {
    @:haxe.warning("-WConstructorInliningCancelled")
    static function main() {
        var a = new Point(3);
        var b = a;
        Sys.println(b.y);
    }
}
