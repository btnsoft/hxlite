@:notNull abstract U(Int) from Int {
  @:op(A != B) @:commutative static function notEqual(a:U, b:Int):Bool;
  @:op(A != B) function notEqual(v:Int):Bool;
}
class Main {
  static function main() {
    var u:U = 3;
    trace(u != 3, u != 4);
  }
}
