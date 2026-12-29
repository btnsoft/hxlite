import cpp.Callable;
class Main {
    static function main() {
        var f = new Callable<Int -> Int>(i -> i);
        Sys.println(f("x"));
    }
}
