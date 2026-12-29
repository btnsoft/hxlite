package haxe.ds;

/* Typed like the others, but the reference interpreter cannot create one either. */
class WeakMap<K:{}, V> implements haxe.Constraints.IMap<K, V> {
	public function new():Void throw new haxe.exceptions.NotImplementedException("Not implemented for this platform");
	public function set(key:K, value:V):Void {}
	public function get(key:K):Null<V> return null;
	public function exists(key:K):Bool return false;
	public function remove(key:K):Bool return false;
	public function keys():Iterator<K> return null;
	public function iterator():Iterator<V> return null;
	public inline function keyValueIterator():KeyValueIterator<K, V> return new haxe.iterators.MapKeyValueIterator(this);
	public function copy():WeakMap<K, V> return null;
	public function toString():String return null;
	public function clear():Void {}
}
