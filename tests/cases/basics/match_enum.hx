enum Item { Empty; Box(v:Int); }
class Main {
    static function main() {
        var v = Box(4);
        var n = switch v {
            case Box(x) if (x > 0): x;
            case _: 0;
        };
        Sys.println(n);
    }
}
