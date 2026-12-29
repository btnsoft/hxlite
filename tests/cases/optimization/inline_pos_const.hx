class A { public static inline function f(i:Int) {
  if (i > 0)
   throw "x"; return i; } }
class Main { static function main() {
 trace(A.f(1)); } }
