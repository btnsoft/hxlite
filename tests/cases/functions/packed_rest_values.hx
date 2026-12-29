class Main {
    static var size = count(1, 2, 3);

    static function count(...items:Int) return items.length;
    static function create() return count();
    static function supply():haxe.Rest<Int> return [3, 4];

    static function main() {
        static var empty = create();
        static var spread = count(...supply());
        Sys.println(size);
        Sys.println(empty);
        Sys.println(spread);
        Sys.println(count(...[1, 2, 3, 4]));
    }
}
