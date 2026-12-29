class Point {
    public var x = 0.;
    public inline function new() {}
    public inline function same(a:Point):Point return a;
    public inline function show(a:Point) trace(a);
    public inline function loose(a:Dynamic):Float return a.x;
}

class Main {
    static function main() {
        var p = new Point();
        var q = inline new Point();
        trace(p.loose(q));
    }
}
