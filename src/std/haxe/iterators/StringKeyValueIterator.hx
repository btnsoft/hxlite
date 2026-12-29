package haxe.iterators;

class StringKeyValueIterator {
	var offset = 0;
	var s:String;

	public inline function new(s:String) this.s = s;
	public inline function hasNext():Bool return offset < s.length;
	public inline function next():{key:Int, value:Int} return {key: offset, value: StringTools.unsafeCodeAt(s, offset++)};
}
