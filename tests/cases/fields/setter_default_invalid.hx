class Main {
    static var count(default, set):Int;
    static function set_count(v = "wrong") return 1;
    static function main() Sys.println(set_count());
}
