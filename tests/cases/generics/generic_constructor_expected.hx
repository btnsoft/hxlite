@:generic class D<T> { public var a:haxe.ds.Vector<T>; public function new(v) a = v; }
abstract V<T>(D<T>) {
  public inline function new(a) this = a;
  public inline function copy() return new V(new D(this.a.copy()));
}
class Main { static function main() trace("ok"); }
