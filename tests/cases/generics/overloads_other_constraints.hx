class E { extern inline overload public static function f<T:String>(i:T):String return "S"; extern inline overload public static function f<T>(i:T):String return "T"; }
class Main { static function main() { trace(E.f(1)); trace(E.f("")); } }
