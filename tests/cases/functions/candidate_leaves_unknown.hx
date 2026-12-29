abstract CB<T>(T->Void) from T->Void {
  public function invoke(v:T) this(v);
  @:from static function fromNiladic<A>(f:Void->Void):CB<A> return (_:A) -> f();
}
class Main {
  static function handle(cb:CB<Int>) cb.invoke(1);
  static function main() {
    var p = null;
    handle(_ -> { p = null; });
    p = "x";
    trace(p);
  }
}
