package haxe.ds;

import haxe.Constraints.IMap;

class ObjectMap<K:{}, V> implements IMap<K, V> {
	var h:Dynamic;

	public function new():Void h = NativeMap.create(2);
	public function set(key:K, value:V):Void NativeMap.set(h, key, value);
	public function get(key:K):Null<V> return NativeMap.get(h, key);
	public function exists(key:K):Bool return NativeMap.exists(h, key);
	public function remove(key:K):Bool return NativeMap.remove(h, key);
	public function keys():Iterator<K> return NativeMap.snapshot((cast NativeMap.keys(h) : Array<K>));
	public function iterator():Iterator<V> return NativeMap.snapshot([for (k in (cast NativeMap.keys(h) : Array<K>)) (NativeMap.get(h, k) : V)]);
	public function keyValueIterator():KeyValueIterator<K, V> return new haxe.iterators.MapKeyValueIterator(this);
	public function copy():ObjectMap<K, V> {
		var c = new ObjectMap<K, V>();
		c.h = NativeMap.copy(h);
		return c;
	}
	public function toString():String return NativeMap.toString(h);
	public function clear():Void NativeMap.clear(h);
}
