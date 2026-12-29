class S<K:String, V> {
  public var m:haxe.Constraints.IMap<K, V>;
  public function new() m = new Map<K, V>();
}
class Main {
  static function main() {
    var s = new S<String, Int>();
    s.m.set("a", 1);
    trace(s.m.get("a"));
  }
}
