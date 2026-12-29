class Main {
    static var box = {v:4};
    static inline function add(n:Int) return box.v += n;
    static function value(n:Int) return n;
    static function main() {
        var x = 9, y = 9;
        var a = add((x > y ? y : (box.v = x)) - (true ? {var q = box.v = 7; value(0);} : 0));
        Sys.println(a + "," + box.v);
        var b = (box.v = value(9)) - {box.v = 7; 0;};
        Sys.println(b + "," + box.v);
        var c = (box.v = 9) - {box.v = box.v + 1; 0;};
        Sys.println(c + "," + box.v);
    }
}
