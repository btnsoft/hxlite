package haxe.ds;

@:forward(copy, filter, indexOf, iterator, keyValueIterator, join, lastIndexOf, map, slice, contains, toString)
abstract ReadOnlyArray<T>(Array<T>) from Array<T> to Iterable<T> {
	public var length(get, never):Int;

	inline function get_length():Int return this.length;
	public inline function concat(a:ReadOnlyArray<T>):Array<T> return this.concat(cast a);
	@:arrayAccess inline function get(i:Int):T return this[i];
}
