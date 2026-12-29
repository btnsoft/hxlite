package haxe;

/* Strings of the interpreter count characters already. */
abstract Ucs2(String) {
	extern public var length(get, never):Int;

	extern inline function new(str:String):Void this = str;
	extern inline function get_length() return this.length;
	extern public inline function toUpperCase():Ucs2 return new Ucs2(this.toUpperCase());
	extern public inline function toLowerCase():Ucs2 return new Ucs2(this.toLowerCase());
	extern public inline function charAt(index:Int):Ucs2 return new Ucs2(this.charAt(index));
	extern public inline function charCodeAt(index:Int):Null<Int> return this.charCodeAt(index);
	extern public inline function indexOf(str:Ucs2, ?startIndex:Int):Int return this.indexOf(str.toNativeString(), startIndex);
	extern public inline function lastIndexOf(str:Ucs2, ?startIndex:Int):Int
		return startIndex == null ? this.lastIndexOf(str.toNativeString()) : this.lastIndexOf(str.toNativeString(), startIndex);
	extern public inline function split(delimiter:Ucs2):Array<Ucs2> return cast this.split(delimiter.toNativeString());
	extern public inline function substr(pos:Int, ?len:Int):Ucs2 return new Ucs2(len == null ? this.substr(pos) : this.substr(pos, len));
	extern public inline function substring(startIndex:Int, ?endIndex:Int):Ucs2
		return new Ucs2(endIndex == null ? this.substring(startIndex) : this.substring(startIndex, endIndex));
	extern public inline function toNativeString():String return this;
	extern public static inline function fromCharCode(code:Int):Ucs2 return new Ucs2(String.fromCharCode(code));
}
