import haxe.Constraints.IMap;
class Impl<K, V> { public var m:IMap<K, V>; public function new(m:IMap<K, V>) this.m = m; }
abstract SM<K, V>(Impl<K, V>) {
  public static function from<K, V>(m:IMap<K, V>) return new SM<K, V>(m);
  function new<K, V>(m:IMap<K, V>) this = new Impl<K, V>(m.copy());
  public function get(k:K) return this.m.get(k);
}
class Main { static function main() trace(SM.from(["a" => 1]).get("a")); }
