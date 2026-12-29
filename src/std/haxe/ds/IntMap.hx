package haxe.ds;

import haxe.Constraints.IMap;

class IntMap<T> implements IMap<Int, T> {
	var h:Dynamic;

	public function new():Void h = NativeMap.create(0);
	public function set(key:Int, value:T):Void NativeMap.set(h, key, value);
	public function get(key:Int):Null<T> return NativeMap.get(h, key);
	public function exists(key:Int):Bool return NativeMap.exists(h, key);
	public function remove(key:Int):Bool return NativeMap.remove(h, key);
	public function keys():Iterator<Int> return NativeMap.snapshot((cast NativeMap.keys(h) : Array<Int>));
	public function iterator():Iterator<T> return NativeMap.snapshot([for (k in (cast NativeMap.keys(h) : Array<Int>)) (NativeMap.get(h, k) : T)]);
	public function keyValueIterator():KeyValueIterator<Int, T> return new haxe.iterators.MapKeyValueIterator(this);
	public function copy():IntMap<T> {
		var c = new IntMap<T>();
		c.h = NativeMap.copy(h);
		return c;
	}
	public function toString():String return NativeMap.toString(h);
	public function clear():Void NativeMap.clear(h);
}
