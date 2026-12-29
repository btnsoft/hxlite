class A { public static inline function f(i:Null<Int>) {
 return i << 1; } }
class Main { static function main() {
 var n = null;
 trace(A.f(n)); } }
