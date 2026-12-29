class A { public static function foldLeft(x:Int) return x + 1; }
class Main {
  static function f<A, B>(x:A, y:B):Int return A.foldLeft(1);
  static function main() trace(f("", ""));
}
