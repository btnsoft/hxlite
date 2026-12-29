package haxe;

abstract DynamicAccess<T>(Dynamic<T>) from Dynamic<T> to Dynamic<T> {
	public inline function new() this = {};
	@:arrayAccess public inline function get(key:String):Null<T> return Reflect.field(this, key);
	@:arrayAccess public inline function set(key:String, value:T):T {
		Reflect.setField(this, key, value);
		return value;
	}
	public inline function exists(key:String):Bool return Reflect.hasField(this, key);
	public inline function remove(key:String):Bool return Reflect.deleteField(this, key);
	public inline function keys():Array<String> return Reflect.fields(this);
	public inline function copy():DynamicAccess<T> return Reflect.copy(this);
	public function iterator():Iterator<T> return [for (k in Reflect.fields(this)) (Reflect.field(this, k) : T)].iterator();
	public function keyValueIterator():KeyValueIterator<String, T>
		return [for (k in Reflect.fields(this)) {key: k, value: (Reflect.field(this, k) : T)}].iterator();
}
