class A { public static inline function f(i:Null<Int>) {
  var z = 1; 
  z = i * 2;
  return z; } }
class Main { static function main() {
 var d = null;
 trace(A.f(d)); } }
