package haxe.iterators;

class StringIteratorUnicode {
	var offset = 0;
	var s:String;

	public inline function new(s:String) this.s = s;
	public inline function hasNext() return offset < s.length;
	public inline function next():Int return StringTools.fastCodeAt(s, offset++);
	static public inline function unicodeIterator(s:String) return new StringIteratorUnicode(s);
}
