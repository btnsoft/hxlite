class Point {
    public var x:Float;
    public inline function new(x:Float) this.x = x;
    public inline function add(a:Point, b:Point) x = a.x + b.x;
    public inline function twice(a:Point) add(a, a);
    public inline function same(a:Point):Point return a;
    public function copy(a:Point) x = a.x;
    public static inline function read(a:Point) return a.x;
}

class Main {
    static function main() {
        var p = inline new Point(1);
        var q = inline new Point(2);
        p.add(p, q);
        trace(p.x);
        p.twice(q);
        trace(p.x);
        inline p.copy(q);
        trace(p.x, Point.read(q));
        var again = p.same(q);
        again.x = 7;
        trace(q.x);
    }
}
