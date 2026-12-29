typedef Point = { var x:Int; }
class Main {
    static function read(p:Point):Int return p.x;
    static function main() {
        var p = {x: 2, y: 3};
        Sys.println(read(p));
    }
}
