class Main {
    macro static function f(value:Array<Int>) return macro $v{value};
    static function main() Sys.println(f([1,-2,(-3)]));
}
