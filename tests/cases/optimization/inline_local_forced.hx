class Main { static function main() { inline function f(x:Int) { trace(x); return x + 1; } var a = inline f(1) + f(2); trace(a); inline f(5); } }
