class Main {
    static inline function get() {
        Sys.println("called");
        return 1;
    }
    static inline function ignore(value:Int) return 4;
    static function main() {
        static var item = ignore(get());
        Sys.println(item);
    }
}
