enum T { A; B; C; }
enum U { X(t:T); Y(a:Int); }
class Main {
  static function at(f:Void->Dynamic) trace(try Std.string(f()) catch (e) e.message);
  static function a1(t:T) return switch t { case A | B | C: 1; }
  static function a2(t:T) return switch t { case A | B: 1; case C: 2; }
  static function a3(t:T) return switch t { case A | B | C: 1; case _: 2; }
  static function a4(u:U) return switch u { case X(_) | Y(_): 1; }
  static function a5(u:U) return switch u { case X(A | B | C): 1; case Y(_): 2; }
  static function a6(b:Bool) return switch b { case true | false: 1; }
  static function a7(t:T, s:T) return switch [t, s] { case [A | B | C, A]: 1; case [_, _]: 2; }
  static function a8(t:T) return switch t { case A, B, C: 1; }
  static function a9(t:T) return switch t { case A: 1; case B | C: 1; }
  static function b1(t:T, g:Bool) return switch t { case A | B | C if (g): 1; case _: 2; }
  static function b2(u:U) return switch u { case X(t = (A | B | C)): Std.string(t); case Y(_): "y"; }
  static function b3(o:{t:T}) return switch o { case {t: A | B | C}: 1; }
  static function b4(t:T) return switch t { case (A | B) | C: 1; }
  static function b5(t:Null<T>) return switch t { case A | B | C: 1; }
  static function main() { at(() -> a1(null)); at(() -> a2(null)); at(() -> a3(null)); at(() -> a4(null)); at(() -> a5(X(null))); at(() -> a5(null)); at(() -> a6(null)); at(() -> a7(null, A)); at(() -> a7(null, null)); at(() -> a8(null)); at(() -> a9(null)); at(() -> b1(null, true)); at(() -> b1(null, false)); at(() -> b2(X(null))); at(() -> b3({t: null})); at(() -> b4(null)); at(() -> b5(null)); }
}
