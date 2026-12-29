class A { public static inline function f(i:Dynamic) {
  return i
  - 1; } }
class Main { static function main() {
 var d:Dynamic = "a";
 trace(A.f(d)); } }
