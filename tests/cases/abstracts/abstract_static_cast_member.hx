abstract M(Float) from Float {
  @:to public static function f(a:Float):Int return Std.int(a);
  @:to public static inline function g(a:Float):String return "g" + a;
  @:to static function pr(a:Float):Array<Int> return [1];
  public function me() return f() + g();
  public static function st(m:M) return m.f() + m.pr().length;
}
class Main { static function main() {
  var m:M = 2.5; trace(m.f(), m.g()); trace(m.me(), M.st(m));
  var i:Int = m; var s:String = m; trace(i, s);
  var q = m.f; trace(q()); trace([m, 3.5].map(x -> x.f()));
} }
