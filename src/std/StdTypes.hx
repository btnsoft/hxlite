@:coreType abstract Void {}
@:coreType @:notNull @:runtimeValue abstract Float {}
@:coreType @:notNull @:runtimeValue abstract Int to Float {}
@:coreType @:notNull @:runtimeValue abstract Bool {}
@:coreType abstract Null<T> from T to T {}
@:coreType @:runtimeValue abstract Dynamic<T> {}
typedef Iterator<T> = {
	function hasNext():Bool;
	function next():T;
}
typedef Iterable<T> = {
	function iterator():Iterator<T>;
}
typedef KeyValueIterator<K, V> = Iterator<{key:K, value:V}>;
typedef KeyValueIterable<K, V> = {
	function keyValueIterator():KeyValueIterator<K, V>;
}
extern interface ArrayAccess<T> {}
