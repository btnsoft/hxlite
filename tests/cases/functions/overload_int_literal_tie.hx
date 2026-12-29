class E { extern inline overload public static function f(i:Null<Int>):String return "I"; extern inline overload public static function f(i:Float):String return "F"; }
class Main { static function main() { E.f(1); } }
