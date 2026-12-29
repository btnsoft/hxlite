class Main {
    static function get() return 1;
    static inline function identity(value:Int) return value;
    static function main() {
        static var item = identity(get());
        Sys.println(item);
    }
}
