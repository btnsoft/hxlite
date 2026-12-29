package haxe.ds;

private class HashMapData<K:{function hashCode():Int;}, V> {
	public var keys:IntMap<K>;
	public var values:IntMap<V>;

	public function new() {
		keys = new IntMap();
		values = new IntMap();
	}
}

abstract HashMap<K:{function hashCode():Int;}, V>(HashMapData<K, V>) {
	public function new() this = new HashMapData();
	@:arrayAccess public function set(k:K, v:V) {
		this.keys.set(k.hashCode(), k);
		this.values.set(k.hashCode(), v);
	}
	@:arrayAccess public function get(k:K) return this.values.get(k.hashCode());
	public function exists(k:K) return this.values.exists(k.hashCode());
	public function remove(k:K) {
		this.values.remove(k.hashCode());
		return this.keys.remove(k.hashCode());
	}
	public function keys() return this.keys.iterator();
	public function copy():HashMap<K, V> {
		var d = new HashMapData<K, V>();
		d.keys = this.keys.copy();
		d.values = this.values.copy();
		return cast d;
	}
	public function iterator() return this.values.iterator();
	public function keyValueIterator():KeyValueIterator<K, V> {
		var ks = [for (k in this.keys) k], i = 0;
		return {hasNext: () -> i < ks.length, next: () -> { var k = ks[i++]; {key: k, value: this.values.get(k.hashCode())}; }};
	}
	public function clear():Void {
		this.keys.clear();
		this.values.clear();
	}
}
