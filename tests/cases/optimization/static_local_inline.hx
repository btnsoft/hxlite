class Main { static inline function f(i:Int) { var z = i + 1; return z; } static function main() { static var v = f(3); trace(v); } }
