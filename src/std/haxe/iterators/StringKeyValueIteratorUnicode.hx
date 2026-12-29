package haxe.iterators;

class StringKeyValueIteratorUnicode {
	var at = 0;
	var s:String;

	public inline function new(s:String) this.s = s;
	public inline function hasNext() return at < s.length;
	public inline function next():{key:Int, value:Int} {
		var k = at++;
		return {key: k, value: StringTools.fastCodeAt(s, k)};
	}
	static public inline function unicodeKeyValueIterator(s:String) return new StringKeyValueIteratorUnicode(s);
}
