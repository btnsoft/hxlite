package haxe.iterators;

class DynamicAccessIterator<T> {
	final access:DynamicAccess<T>;
	final keys:Array<String>;
	var index = 0;

	public inline function new(access:DynamicAccess<T>) {
		this.access = access;
		keys = access.keys();
	}
	public inline function hasNext():Bool return index < keys.length;
	public inline function next():T return access[keys[index++]];
}
