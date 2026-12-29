class E { extern inline overload public static function f(i:Null<Bool>):String return "N"; extern inline overload public static function f(i:Dynamic):String return "D"; }
class Main { static function main() { trace(E.f(true)); trace(E.f(1)); trace(E.f(null)); } }
