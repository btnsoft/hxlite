class E { extern inline overload public static function f(i:Array<Int>):String return "I"; extern inline overload public static function f(i:Array<Dynamic>):String return "D"; extern inline overload public static function f(i:{length:Int}):String return "L"; }
class Main { static function main() { trace(E.f([1])); trace(E.f(["a"])); trace(E.f({length:1})); } }
