class Main {
    static function main() {
        var start = 2;
        inline function next(n:Int) return start + n;
        static var item = next(3);
        Sys.println(item);
    }
}
