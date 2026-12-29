class Main {
    macro static function f(value:Int) return macro $v{value};
    static function main() Sys.println(f((2:Int)));
}
