package haxe.ds;

import haxe.Constraints.IMap;

class StringMap<T> implements IMap<String, T> {
	var h:Dynamic;

	public function new():Void h = NativeMap.create(1);
	public function set(key:String, value:T):Void NativeMap.set(h, key, value);
	public function get(key:String):Null<T> return NativeMap.get(h, key);
	public function exists(key:String):Bool return NativeMap.exists(h, key);
	public function remove(key:String):Bool return NativeMap.remove(h, key);
	public function keys():Iterator<String> return NativeMap.snapshot((cast NativeMap.keys(h) : Array<String>));
	public function iterator():Iterator<T> return NativeMap.snapshot([for (k in (cast NativeMap.keys(h) : Array<String>)) (NativeMap.get(h, k) : T)]);
	public function keyValueIterator():KeyValueIterator<String, T> return new haxe.iterators.MapKeyValueIterator(this);
	public function copy():StringMap<T> {
		var c = new StringMap<T>();
		c.h = NativeMap.copy(h);
		return c;
	}
	public function toString():String return NativeMap.toString(h);
	public function clear():Void NativeMap.clear(h);
}
