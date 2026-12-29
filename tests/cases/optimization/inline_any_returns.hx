class Main {
  static inline function f(n:Int):Any { if (n >= 0) return n; else return haxe.Int64.make(0, n); }
  static function main() { var o:Null<Any>; o = f(3); trace(o); }
}
