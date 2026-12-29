class A { public static inline function f(i:Array<Int>) {
  return i[0] + 1; } }
class Main { static function main() {
 var d:Array<Int> = null;
 trace(A.f(d)); } }
