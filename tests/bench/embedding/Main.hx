class Mover {
    var x:Int = 3;
    var y:Int = 7;
    public function new() {}
    public function step():Int {
        x += 3;
        y += 5;
        if (x >= 1000) x -= 1000;
        if (y >= 1000) y -= 1000;
        return x + y;
    }
}
class Main {
    static var held:Array<Int>;
    public static function tick(n:Int):Int return n * 3 + 1;
    public static var entry:Int->Int = tick;
    public static function count(n:Int):Int {
        var s = 0, x = 0;
        while (n > 0) {
            x += 17;
            if (x >= 1009) x -= 1009;
            s += x;
            n -= 1;
        }
        return s;
    }
    public static function fib(n:Int):Int {
        if (n < 2) return n;
        return fib(n-1) + fib(n-2);
    }
    public static function fill(n:Int):Int {
        var a = new Array<Int>();
        var i = 0, x = 0;
        while (i < n) {
            a.push(x);
            x += 1;
            if (x == 251) x = 0;
            i += 1;
        }
        held = a;
        return a.length;
    }
    public static function lists(n:Int):Int {
        var a = held, i = 0, s = 0;
        var p = 0;
        while (p < 6) {
            i = 0;
            while (i < n) {
                var v = a[i] + 1;
                a[i] = v;
                s += v;
                i += 1;
            }
            p += 1;
        }
        return s;
    }
    public static function motion(n:Int):Int {
        var b = new Mover(), s = 0;
        while (n > 0) {
            s += b.step();
            n -= 1;
        }
        return s;
    }
    public static function size(n:Int):Int return held.length + n;
    public static function clearData(n:Int):Int { held = null; return n; }
}
