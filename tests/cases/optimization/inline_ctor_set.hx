class Point {
    public var x:Int;
    public var y:Int;
    public var z:Int = 2;
    public extern inline function new(n:Int) x = n;
}
class Main {
    static function main() {
        var a = new Point(30);
        var b = a;
        b.y = 10;
        Sys.println(a.x + a.y + b.z);
    }
}
