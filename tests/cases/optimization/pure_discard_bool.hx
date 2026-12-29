class Main {
    @:pure static function f(i:Int) { Sys.println(i); return true; }
    static function main() {
        f(1) && f(2);
        f(3) || f(4);
        [f(5),f(6)];
        var unused = f(7);
    }
}
