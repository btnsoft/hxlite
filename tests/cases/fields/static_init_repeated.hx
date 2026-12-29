class Main {
    static inline function twice(value:Int) return value + value;
    static function main() {
        static var item = twice([7][0]);
        Sys.println(item);
    }
}
