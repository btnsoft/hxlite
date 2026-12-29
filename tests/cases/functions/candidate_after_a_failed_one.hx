enum Handled<S> { Finish:Handled<S>; Clog(e:S):Handled<S>; }
class Fut<T> { public var v:T; public function new(v) this.v = v; public function map<R>(f:T->R):Fut<R> return new Fut(f(v)); }
abstract Handler<I, S>(I->Fut<Handled<S>>) {
  inline function new(f) this = f;
  public function apply(i:I) return this(i);
  @:from static function ofSafe<I>(f:I->Fut<Handled<Bool>>):Handler<I, Bool> return new Handler(f);
  @:from static function ofUnknown<I, Q>(f:I->Fut<Handled<Q>>):Handler<I, Q> return new Handler(f);
}
class Main {
  static function forEach<S>(h:Handler<Int, S>) return h.apply(1).v;
  static function main() trace(forEach(function(item) { return new Fut(2).map(function(o):Handled<String> return Clog("x" + o)); }));
}
