class Main {
    static inline var initial = { var n = 2; n + 1; };
    static inline function ignore(n:Int) return 8;
    static function main() {
        var local = 1;
        inline function twice(n:Int) return n + n;
        inline function get() return ignore(local + 1);
        static var a = twice(initial);
        static var b = { inline function value() return 7; value(); };
        static var c = get();
        Sys.println(a);
        Sys.println(b);
        Sys.println(c);
    }
}
