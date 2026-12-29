class Main {
    static function main() {
        var m:Map<Int,Int> = [1 => 2];
        var it = m.iterator();
        m[1] = 18;
        Sys.println([it, it.next(), it.hasNext(), it.next()]);
        var s = ["x" => "keep"];
        var keys = s.keys(), values = s.iterator();
        s.remove("x");
        Sys.println([keys.next(),values.next(),keys.hasNext()]);
    }
}
