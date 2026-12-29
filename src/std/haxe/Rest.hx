package haxe;

import haxe.iterators.RestIterator;
import haxe.iterators.RestKeyValueIterator;

@:coreApi abstract Rest<T>(Array<T>) {
	public var length(get, never):Int;

	inline function get_length():Int return this.length;
	@:from public static inline function of<T>(array:Array<T>):Rest<T> return new Rest(array);
	inline function new(array:Array<T>):Void this = array;
	@:arrayAccess inline function get(index:Int):T return this[index];
	@:to public inline function toArray():Array<T> return this.copy();
	public inline function iterator():RestIterator<T> return new RestIterator<T>(...this);
	public inline function keyValueIterator():RestKeyValueIterator<T> return new RestKeyValueIterator<T>(...this);
	public inline function append(item:T):Rest<T> {
		var a = this.copy();
		a.push(item);
		return new Rest(a);
	}
	public inline function prepend(item:T):Rest<T> {
		var a = this.copy();
		a.unshift(item);
		return new Rest(a);
	}
	public inline function toString():String return this.toString();
}
