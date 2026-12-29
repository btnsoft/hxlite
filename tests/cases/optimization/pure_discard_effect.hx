class Main {
    function new() {}
    static function target() { Sys.println("self"); return new Main(); }
    static function next(n:Int) { Sys.println(n); return n; }
    @:pure function add(a:Int,b:Int) { Sys.println("inside"); return a+b; }
    static function main() {
        target().add(next(2),next(3));
        Sys.println(target().add(4,5));
    }
}
