@:final class G<E> {
  public function new() {}
  public function hasNext():Bool return false;
  public function next():Null<E> return null;
}
class Main {
  static function it<E>():Iterable<E> return { iterator: function() { return new G(); } };
  static function main() { for (x in it()) trace(x); trace("ok"); }
}
