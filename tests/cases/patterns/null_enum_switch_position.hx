enum T { A; B; }
enum U { X(t:T); Y(a:Int, u:U); Z; }
class Main {
  static function at(f:Void->Void) try f() catch (e) { var s = e.stack.toString().split("\n"); trace(e.message, s[s.length - 1]); }
  static function n1(u:U)
    switch (u) {
      case X(A):
        trace(1);
      case X(B):
        trace(2);
      case _:
    }
  static function n2(u:U)
    switch u {
      case Y(_,
          X(A)):
        trace(1);
      case Y(_, Z): trace(3);
      case _:
    }
  static function n3(t:T, u:T)
    switch [t,
        u] {
      case [A, A]: trace(1);
      case [A, B]: trace(1);
      case _:
    }
  static function n4(o:{t:T})
    switch
      o {
      case {t: A}: trace(1);
      case {t: B}: trace(1);
    }
  static function n5(t:T) {
    var x = switch
      t {
      case A: 1;
      case _: 2;
    }
  }
  static function n6(t:T) return t.match(
      A);
  static function n7(t:T)
    if (true && switch
      t { case B: true; case A: false; }) trace(1);
  static function n8(a:Array<T>)
    switch a {
      case [A]: trace(1);
      case [B]: trace(2);
      case _:
    }
  static function n9(t:T)
    switch t {
      case A | B: trace(1);
    }
  static function main() {
    at(() -> n1(X(null))); at(() -> n1(null)); at(() -> n2(Y(1, null))); at(() -> n2(Y(1, X(null)))); at(() -> n3(null, A)); at(() -> n3(A, null)); at(() -> n4({t: null}));
    at(() -> n5(null)); at(() -> { n6(null); }); at(() -> n7(null)); at(() -> n8([null])); at(() -> n9(null));
  }
}
