package haxe.iterators;

import haxe.ds.HashMap;

class HashMapKeyValueIterator<K:{function hashCode():Int;}, V> {
	final map:HashMap<K, V>;
	final keys:Iterator<K>;

	public inline function new(map:HashMap<K, V>) {
		this.map = map;
		keys = map.keys();
	}
	public inline function hasNext():Bool return keys.hasNext();
	public inline function next():{key:K, value:V} {
		var key = keys.next();
		return {key: key, value: map.get(key)};
	}
}
