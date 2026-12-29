class Main {
    static function count(...items:Int) return items.length;
    static function main() {
        static var value = count(1, ...[2, 3]);
        Sys.println(value);
    }
}
